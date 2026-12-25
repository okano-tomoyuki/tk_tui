# tuitk.tcl -- クラスバインディングなど、Tkでもスクリプトで実装されている部分
#
# このファイルを編集したら tools/embed.sh を実行し、src/tuitk_library.c を更新すること。

namespace eval ::tk {
    variable Priv
    array set Priv {}
}

# ------------------------------------------------------------ フォーカス移動

event add <<NextWindow>> <Tab>
event add <<PrevWindow>> <Shift-Tab> <ISO_Left_Tab>
event add <<Cut>> <Control-x> <Shift-Delete>
event add <<Copy>> <Control-c> <Control-Insert>
event add <<Paste>> <Control-v> <Shift-Insert>
event add <<PasteSelection>> <ButtonRelease-2>
event add <<Undo>> <Control-z>
# Tkと同じControl-Shift-zに加えて、Control-yにもする。Control-Shift-zは、キーを区別できる形で送る
# 端末でしかControl-zと区別できないため。
event add <<Redo>> <Control-Z> <Control-y>
event add <<ContextMenu>> <Button-3>
event add <<ToggleSelection>> <Control-Button-1>
event add <<SelectNone>> <Control-backslash>
event add <<LineStart>> <Home> <Control-a>
event add <<LineEnd>> <End> <Control-e>
event add <<SelectLineStart>> <Shift-Home>
event add <<SelectLineEnd>> <Shift-End>
foreach {::tk::c ::tk::k} {
    PrevChar Left  NextChar Right  PrevLine Up  NextLine Down
    PrevWord Control-Left  NextWord Control-Right  PrevPara Control-Up  NextPara Control-Down
} {
    event add <<$::tk::c>> <$::tk::k>
    event add <<Select$::tk::c>> <Shift-$::tk::k>
}
unset ::tk::c ::tk::k
# 多くの端末はControl-slashをControl-underscoreと同じ文字で送る。
event add <<SelectAll>> <Control-slash> <Control-underscore>

bind all <<NextWindow>> {tk::TabToWindow [tk_focusNext %W]}
bind all <<PrevWindow>> {tk::TabToWindow [tk_focusPrev %W]}

proc ::tk::TabToWindow w {
    set old [focus]
    if {$old ne ""} {event generate $old <<TraverseOut>>}
    if {![winfo exists $w]} return
    focus $w
    event generate $w <<TraverseIn>>
}

# 端末には「閉じる」ボタンのある枠が無いため、どの画面からでも終了できるようにする。
bind all <Control-c> {tk::Interrupt %W}
bind all <Alt-F4> {tuitk::close %W}
# F6とShift+F6で、タスクバーに並ぶ窓を順に移る。アプリケーションが自分で使っているときは除く。
bind all <F6> {tk::CycleWindow %W next <Key-F6>}
bind all <Shift-F6> {tk::CycleWindow %W prev <Shift-Key-F6>}

# Control-cは「閉じる」。ただし、文字列を選択しているときのコピーと、アプリケーションが自分で使っているときは除く。
proc ::tk::Interrupt w {
    if {![winfo exists $w]} return
    set class [winfo class $w]
    if {$class in {Entry TEntry TCombobox Spinbox TSpinbox}} {
        if {[$w selection present]} return
    } elseif {$class eq "Text"} {
        if {[$w tag ranges sel] ne ""} return
    }
    set events {}
    foreach e [event info] {if {"<Control-Key-c>" in [event info $e]} {lappend events $e}}
    foreach tag [bindtags $w] {
        if {$tag eq "all"} continue
        # <<Copy>>には、クラスの標準の割り当てがある。
        foreach e [concat <Control-c> [expr {$tag eq $class ? {} : $events}]] {if {[bind $tag $e] ne ""} return}
    }
    tuitk::close $w
}

proc ::tk::CycleWindow {w step event} {
    if {[winfo exists $w]} {
        foreach tag [bindtags $w] {
            if {$tag ne "all" && [bind $tag $event] ne ""} return
        }
    }
    if {[grab current] ne ""} return
    tuitk::taskbar $step
}

proc ::tk::FocusOK w {
    if {![winfo viewable $w]} {return 0}
    if {![catch {$w cget -takefocus} value] && $value ne ""} {
        if {[string is boolean -strict $value]} {return [string is true $value]}
        set value [uplevel #0 $value [list $w]]
        if {$value ne ""} {return $value}
    }
    if {![catch {$w cget -state} value] && $value eq "disabled"} {return 0}
    regexp Key|Focus "[bind $w] [bind [winfo class $w]]"
}

proc ::ttk::takefocus w {
    expr {[winfo viewable $w] && [$w instate !disabled]}
}

# トップレベル内のウィンドウを、Tabで巡る順に並べる。
proc ::tk::FocusOrder w {
    set order [list $w]
    foreach c [winfo children $w] {
        if {[winfo toplevel $c] ne $c} {lappend order {*}[FocusOrder $c]}
    }
    return $order
}

proc ::tk::FocusStep {w step} {
    set order [FocusOrder [winfo toplevel $w]]
    set n [llength $order]
    set at [lsearch -exact $order $w]
    for {set i 1} {$i <= $n} {incr i} {
        set c [lindex $order [expr {($at + $i * $step) % $n}]]
        if {[FocusOK $c]} {return $c}
    }
    return $w
}

proc tk_focusNext w {::tk::FocusStep $w 1}
proc tk_focusPrev w {::tk::FocusStep $w -1}

# ---------------------------------------------------------------- ボタン類

proc ::tk::Inside {w x y} {
    expr {$x >= 0 && $y >= 0 && $x < [winfo width $w] && $y < [winfo height $w]}
}

proc ::tk::ButtonPressed {w on} {
    if {[winfo class $w] in {TButton TCheckbutton TRadiobutton}} {
        $w state [expr {$on ? "pressed" : "!pressed"}]
    } else {
        $w configure -state [expr {$on ? "active" : "normal"}]
    }
}

proc ::tk::ButtonDisabled w {
    if {[string match T* [winfo class $w]]} {return [$w instate disabled]}
    expr {[$w cget -state] eq "disabled"}
}

proc ::tk::ButtonDown w {
    variable Priv
    if {[ButtonDisabled $w]} return
    set Priv(button) $w
    # マウスで操作した後にキーボードへ移れるよう、フォーカスも移す。
    if {[FocusOK $w]} {focus $w}
    ButtonPressed $w 1
}

proc ::tk::ButtonMotion {w x y} {
    variable Priv
    if {[info exists Priv(button)] && $Priv(button) eq $w} {
        ButtonPressed $w [Inside $w $x $y]
    }
}

proc ::tk::ButtonUp {w x y} {
    variable Priv
    if {![info exists Priv(button)] || $Priv(button) ne $w} return
    unset Priv(button)
    if {[ButtonDisabled $w]} return
    ButtonPressed $w 0
    if {[Inside $w $x $y]} {uplevel #0 [list $w invoke]}
}

foreach ::tk::c {Button Checkbutton Radiobutton TButton TCheckbutton TRadiobutton} {
    bind $::tk::c <Button-1> {tk::ButtonDown %W}
    bind $::tk::c <B1-Motion> {tk::ButtonMotion %W %x %y}
    bind $::tk::c <ButtonRelease-1> {tk::ButtonUp %W %x %y}
    bind $::tk::c <space> {uplevel #0 [list %W invoke]}
    bind $::tk::c <Return> {uplevel #0 [list %W invoke]}
}
unset ::tk::c

# ------------------------------------------------------------------- Entry

proc ::tk::EntryInsert {w s} {
    if {$s eq "" || [string is control -strict $s]} return
    if {[$w selection present]} {$w delete sel.first sel.last}
    if {[winfo exists $w]} {$w insert insert $s}
}

proc ::tk::EntryMove {w index} {
    $w icursor $index
    $w selection clear
    $w selection from insert
}

proc ::tk::EntryExtend {w index} {
    if {![$w selection present]} {$w selection from insert}
    $w icursor $index
    $w selection to insert
}

proc ::tk::EntryWord {w dir} {
    set s [$w get]
    set i [$w index insert]
    if {$dir > 0} {
        if {[regexp -indices -start $i {\s+\S} $s m]} {return [lindex $m 1]}
        return end
    }
    set head [string trimright [string range $s 0 $i-1]]
    expr {[string last " " $head] + 1}
}

proc ::tk::EntryDelete {w from to} {
    if {[$w selection present]} {
        $w delete sel.first sel.last
    } else {
        $w delete $from $to
    }
}

proc ::tk::EntryCopy w {
    if {![$w selection present]} {return 0}
    # -showで伏せた内容は、Tkと同じくそのままの形では渡さない。
    set s [string range [$w get] [$w index sel.first] [$w index sel.last]-1]
    # spinboxに-showは無い。
    if {[catch {$w cget -show} show]} {set show ""}
    if {$show ne ""} {set s [string repeat [string index $show 0] [string length $s]]}
    clipboard clear
    clipboard append $s
    return 1
}

foreach ::tk::c {Entry TEntry TCombobox Spinbox TSpinbox} {
    bind $::tk::c <Key> {tk::EntryInsert %W %A}
    # 修飾付きのキーが文字として入力されるのを防ぐ。
    bind $::tk::c <Control-Key> {# nothing}
    bind $::tk::c <Alt-Key> {# nothing}
    bind $::tk::c <Escape> {# nothing}
    bind $::tk::c <Return> {# nothing}
    bind $::tk::c <Tab> {# nothing}
    foreach {::tk::k ::tk::d} {
        PrevChar {[expr {[%W index insert] - 1}]}  NextChar {[expr {[%W index insert] + 1}]}
        PrevWord {[tk::EntryWord %W -1]}           NextWord {[tk::EntryWord %W 1]}
        LineStart 0                                LineEnd end
    } {
        bind $::tk::c <<$::tk::k>> "tk::EntryMove %W $::tk::d"
        bind $::tk::c <<Select$::tk::k>> "tk::EntryExtend %W $::tk::d"
    }
    bind $::tk::c <<PrevLine>> {# nothing}
    bind $::tk::c <<NextLine>> {# nothing}
    bind $::tk::c <BackSpace> {
        if {[%W selection present] || [%W index insert] > 0} {
            tk::EntryDelete %W [expr {[%W index insert] - 1}] insert
        }
    }
    bind $::tk::c <Delete> {tk::EntryDelete %W insert [expr {[%W index insert] + 1}]}
    bind $::tk::c <Control-k> {%W delete insert end}
    bind $::tk::c <Control-u> {%W delete 0 insert}
    bind $::tk::c <<SelectAll>> {%W selection range 0 end; %W icursor end}
    bind $::tk::c <<SelectNone>> {%W selection clear}
    bind $::tk::c <<Clear>> {if {[%W selection present]} {%W delete sel.first sel.last}}
    bind $::tk::c <<Copy>> {tk::EntryCopy %W}
    bind $::tk::c <<Cut>> {if {[tk::EntryCopy %W]} {%W delete sel.first sel.last}}
    bind $::tk::c <<Paste>> {
        if {![catch {clipboard get} tk::Priv(paste)]} {tk::EntryInsert %W $tk::Priv(paste)}
    }
    bind $::tk::c <Button-1> {
        if {[tk::FocusOK %W]} {focus %W}
        tk::EntryMove %W @%x
    }
    bind $::tk::c <B1-Motion> {
        %W icursor @%x
        %W selection to insert
    }
    bind $::tk::c <Double-Button-1> {%W selection range 0 end; %W icursor end}
}
unset ::tk::c ::tk::k ::tk::d

# -------------------------------------------------------------- Scrollbar

proc ::tk::ScrollCall {w args} {
    set cmd [$w cget -command]
    if {$cmd ne ""} {uplevel #0 $cmd $args}
}

proc ::tk::ScrollDown {w x y} {
    variable Priv
    unset -nocomplain Priv(scroll)
    switch -- [$w identify $x $y] {
        slider - thumb {set Priv(scroll) [list $w [$w delta $x $y] [lindex [$w get] 0]]}
        trough1 {ScrollCall $w scroll -1 pages}
        trough2 {ScrollCall $w scroll 1 pages}
        trough {
            # ttkは上下を区別しないため、つまみの中央との位置関係で向きを決める。
            lassign [$w get] a b
            ScrollCall $w scroll [expr {[$w fraction $x $y] < ($a + $b) / 2 ? -1 : 1}] pages
        }
    }
}

proc ::tk::ScrollDrag {w x y} {
    variable Priv
    if {![info exists Priv(scroll)]} return
    lassign $Priv(scroll) sb start first
    if {$sb eq $w} {ScrollCall $w moveto [expr {$first + [$w delta $x $y] - $start}]}
}

foreach ::tk::c {Scrollbar TScrollbar} {
    bind $::tk::c <Button-1> {tk::ScrollDown %W %x %y}
    bind $::tk::c <B1-Motion> {tk::ScrollDrag %W %x %y}
    bind $::tk::c <ButtonRelease-1> {unset -nocomplain ::tk::Priv(scroll)}
    bind $::tk::c <MouseWheel> {tk::ScrollCall %W scroll [expr {-%D / 40}] units}
}
unset ::tk::c

# ---------------------------------------------------------------- Listbox

proc ::tk::ListboxSelectOnly {w index} {
    $w selection clear 0 end
    $w selection set $index
    event generate $w <<ListboxSelect>>
}

proc ::tk::ListboxDown {w index} {
    if {[$w cget -state] eq "disabled"} return
    if {[FocusOK $w]} {focus $w}
    if {$index < 0} return
    $w activate $index
    if {[$w cget -selectmode] eq "multiple"} {
        $w selection [expr {[$w selection includes $index] ? "clear" : "set"}] $index
        event generate $w <<ListboxSelect>>
    } else {
        ListboxSelectOnly $w $index
        $w selection anchor $index
    }
}

# anchorからindexまでを選択する(extended用)。
proc ::tk::ListboxExtend {w index} {
    $w activate $index
    $w see $index
    if {[$w cget -selectmode] ne "extended"} return
    $w selection clear 0 end
    $w selection set anchor $index
    event generate $w <<ListboxSelect>>
}

proc ::tk::ListboxDrag {w y} {
    if {[$w cget -state] eq "disabled" || [$w size] == 0} return
    # 上下にはみ出したら、その方向へ1行ずつ送る。
    if {$y < 0} {$w yview scroll -1 units} elseif {$y >= [winfo height $w]} {$w yview scroll 1 units}
    set index [$w nearest $y]
    if {$index == [$w index active]} return
    switch -- [$w cget -selectmode] {
        browse {$w activate $index; ListboxSelectOnly $w $index}
        extended {ListboxExtend $w $index}
    }
}

proc ::tk::ListboxMove {w index} {
    if {[$w cget -state] eq "disabled" || [$w size] == 0} return
    $w activate $index
    set index [$w index active]
    $w see $index
    if {[$w cget -selectmode] in {browse extended}} {
        ListboxSelectOnly $w $index
        $w selection anchor $index
    }
}

proc ::tk::ListboxPage w {
    lassign [$w yview] a b
    expr {max(1, int(($b - $a) * [$w size] + 0.5) - 1)}
}

proc ::tk::ListboxToggle w {
    if {[$w cget -state] eq "disabled" || [$w size] == 0} return
    if {[$w cget -selectmode] eq "multiple"} {
        ListboxDown $w [$w index active]
    } else {
        ListboxSelectOnly $w [$w index active]
        $w selection anchor active
    }
}

bind Listbox <Button-1> {tk::ListboxDown %W [%W nearest %y]}
bind Listbox <Shift-Button-1> {tk::ListboxExtend %W [%W nearest %y]}
bind Listbox <Control-Button-1> {
    if {[%W cget -selectmode] eq "extended"} {
        %W activate @%x,%y
        %W selection anchor active
        %W selection [expr {[%W selection includes active] ? "clear" : "set"}] active
        event generate %W <<ListboxSelect>>
    }
}
bind Listbox <B1-Motion> {tk::ListboxDrag %W %y}
bind Listbox <MouseWheel> {%W yview scroll [expr {-%D / 40}] units}
bind Listbox <<PrevLine>> {tk::ListboxMove %W [expr {[%W index active] - 1}]}
bind Listbox <<NextLine>> {tk::ListboxMove %W [expr {[%W index active] + 1}]}
bind Listbox <Prior> {tk::ListboxMove %W [expr {[%W index active] - [tk::ListboxPage %W]}]}
bind Listbox <Next> {tk::ListboxMove %W [expr {[%W index active] + [tk::ListboxPage %W]}]}
bind Listbox <Home> {tk::ListboxMove %W 0}
bind Listbox <End> {tk::ListboxMove %W end}
bind Listbox <<SelectPrevLine>> {tk::ListboxExtend %W [expr {max(0, [%W index active] - 1)}]}
bind Listbox <<SelectNextLine>> {tk::ListboxExtend %W [expr {min([%W size] - 1, [%W index active] + 1)}]}
bind Listbox <<PrevChar>> {%W xview scroll -1 units}
bind Listbox <<NextChar>> {%W xview scroll 1 units}
bind Listbox <space> {tk::ListboxToggle %W}
bind Listbox <<PrevWord>> {%W xview scroll -1 pages}
bind Listbox <<NextWord>> {%W xview scroll 1 pages}
bind Listbox <<Copy>> {
    if {[%W curselection] ne ""} {
        clipboard clear
        clipboard append -- [join [lmap ::tk::i [%W curselection] {%W get $::tk::i}] \n]
    }
}
bind Listbox <<SelectNone>> {
    if {[%W cget -selectmode] ne "browse" && [%W curselection] ne ""} {
        %W selection clear 0 end
        event generate %W <<ListboxSelect>>
    }
}
bind Listbox <<SelectAll>> {
    if {[%W cget -selectmode] in {multiple extended}} {
        %W selection set 0 end
        event generate %W <<ListboxSelect>>
    }
}

# --------------------------------------------------------------- Combobox

namespace eval ::ttk::combobox {}

proc ::ttk::combobox::Post cb {
    if {[$cb instate disabled]} return
    uplevel #0 [$cb cget -postcommand]
    if {![winfo exists $cb]} return
    set values [$cb cget -values]
    set w $cb.popdown
    destroy $w
    toplevel $w
    wm overrideredirect $w 1
    wm protocol $w WM_DELETE_WINDOW [list ttk::combobox::Unpost $cb]
    frame $w.f -relief solid -bd 1
    set rows [expr {max(1, min([llength $values], [$cb cget -height]))}]
    lassign [tuitk::pixelcell] uw uh
    listbox $w.f.l -bd 0 -height $rows -width [expr {max(1, [winfo width $cb] / $uw - 3)}] \
        -yscrollcommand [list $w.f.sb set]
    $w.f.l insert end {*}$values
    ttk::scrollbar $w.f.sb -command [list $w.f.l yview]
    if {[llength $values] > $rows} {pack $w.f.sb -side right -fill y}
    pack $w.f.l -side left -fill both -expand 1
    pack $w.f -fill both -expand 1

    # 下に入り切らず、上の方が広ければ上に開く。
    set y [expr {[winfo rooty $cb] + [winfo height $cb]}]
    set below [expr {[winfo screenheight $cb] - $y}]
    set height [expr {($rows + 2) * $uh}]
    if {$height > $below && [winfo rooty $cb] > $below} {
        set height [expr {min($height, [winfo rooty $cb])}]
        set y [expr {[winfo rooty $cb] - $height}]
    } else {
        set height [expr {max(3 * $uh, min($height, $below))}]
    }
    wm geometry $w [winfo width $cb]x$height+[winfo rootx $cb]+$y
    raise $w

    set current [$cb current]
    if {$current < 0} {set current 0}
    $w.f.l activate $current
    $w.f.l selection set $current
    $w.f.l see $current

    foreach key {Return space} {bind $w.f.l <$key> "[list ttk::combobox::Choose $cb]; break"}
    foreach key {Escape Tab} {bind $w.f.l <$key> "[list ttk::combobox::Unpost $cb]; break"}
    bind $w.f.l <ButtonRelease-1> [list ttk::combobox::Choose $cb]
    bind $w <Button-1> [list ttk::combobox::Outside $cb %W %x %y]
    set ::tk::Priv(comboGrab) [grab current]
    grab set $w
    focus $w.f.l
    $w.f.l see $current
}

proc ::ttk::combobox::Unpost cb {
    if {[winfo exists $cb.popdown]} {
        destroy $cb.popdown
        set grab $::tk::Priv(comboGrab)
        if {$grab ne "" && [winfo exists $grab]} {catch {grab set $grab}}
    }
    if {[winfo exists $cb]} {focus $cb}
}

proc ::ttk::combobox::Choose cb {
    set l $cb.popdown.f.l
    set sel [$l curselection]
    Unpost $cb
    if {[llength $sel]} {Select $cb [lindex $sel 0]}
}

proc ::ttk::combobox::Select {cb index} {
    $cb current $index
    # 編集できないときに選択状態にすると、Ctrl+Cがコピーになり窓を閉じられなくなる。
    if {[$cb instate !readonly]} {$cb selection range 0 end}
    event generate $cb <<ComboboxSelected>>
}

proc ::ttk::combobox::Outside {cb w x y} {
    if {$w eq "$cb.popdown" && ![::tk::Inside $w $x $y]} {Unpost $cb}
}

proc ::ttk::combobox::Press {cb x y} {
    if {[$cb instate disabled]} return
    focus $cb
    if {[$cb instate readonly] || [$cb identify $x $y] eq "downarrow"} {
        Post $cb
        return -code break
    }
}

proc ::ttk::combobox::Step {cb step} {
    set index [expr {[$cb current] + $step}]
    if {[$cb instate !disabled] && $index >= 0 && $index < [llength [$cb cget -values]]} {
        Select $cb $index
    }
}

bind TCombobox <Down> {ttk::combobox::Post %W}
bind TCombobox <MouseWheel> {ttk::combobox::Step %W [expr {%D > 0 ? -1 : 1}]}
# 編集できないときは、ボタンと同じ操作でも開けるようにする。
bind TCombobox <space> {
    if {[%W instate readonly]} {ttk::combobox::Post %W} else {tk::EntryInsert %W %A}
}
bind TCombobox <Button-1> "ttk::combobox::Press %W %x %y\n[bind TEntry <Button-1>]"

# --------------------------------------------------------------- Spinbox

namespace eval ::ttk::spinbox {}

array set ::tk::Priv {spin {} scale {} sash {}}

# 右端のボタンの上なら、その向き(upかdown)を返す。
proc ::tk::SpinButton {w x y} {
    switch -- [$w identify $x $y] {
        buttonup - uparrow {return up}
        buttondown - downarrow {return down}
    }
}

proc ::tk::SpinPress {w x y} {
    set ::tk::Priv(spin) [SpinButton $w $x $y]
    if {$::tk::Priv(spin) eq ""} return
    if {[FocusOK $w]} {focus $w}
    SpinStep $w $::tk::Priv(spin)
    return -code break
}

proc ::tk::SpinStep {w dir} {
    if {[winfo class $w] eq "TSpinbox"} {
        event generate $w [expr {$dir eq "up" ? "<<Increment>>" : "<<Decrement>>"}]
    } else {
        $w invoke button$dir
    }
}

# ttk::spinboxの増減。dirは1か-1。
proc ::ttk::spinbox::Spin {w dir} {
    variable Last
    if {[$w instate disabled]} return
    set values [$w cget -values]
    if {[llength $values]} {
        set end [expr {[llength $values] - 1}]
        # 同じ値が並んでいても先へ進めるよう、前回の位置を優先する。
        if {![info exists Last($w)] || [lindex $values $Last($w)] ne [$w get]} {
            set Last($w) [lsearch -exact $values [$w get]]
        }
        set i [Limit $w [expr {$Last($w) + $dir}] 0 $end]
        set Last($w) $i
        $w set [lindex $values $i]
    } else {
        set from [$w cget -from]
        if {[scan [$w get] %f v] == 1} {
            set v [expr {$v + $dir * [$w cget -increment]}]
        } else {
            set v $from
        }
        $w set [Format $w [Limit $w $v $from [$w cget -to]]]
    }
    if {![winfo exists $w]} return
    # 編集できないときに選択状態にすると、Ctrl+Cがコピーになり窓を閉じられなくなる。
    if {[$w instate !readonly]} {$w selection range 0 end; $w icursor end}
    uplevel #0 [$w cget -command]
}

proc ::ttk::spinbox::Limit {w v min max} {
    set wrap [$w cget -wrap]
    if {$v < $min} {return [expr {$wrap ? $max : $min}]}
    if {$v > $max} {return [expr {$wrap ? $min : $max}]}
    return $v
}

proc ::ttk::spinbox::Format {w v} {
    set format [$w cget -format]
    if {$format eq ""} {
        # Tkと同じく、-incrementの最上位の桁までを表示する。
        set step [expr {abs([$w cget -increment])}]
        set digits [expr {$step > 0 && $step < 1 ? int(ceil(-log10($step))) : 0}]
        set format %.${digits}f
    }
    format $format $v
}

foreach ::tk::c {Spinbox TSpinbox} {
    bind $::tk::c <Up> {tk::SpinStep %W up}
    bind $::tk::c <Down> {tk::SpinStep %W down}
    bind $::tk::c <MouseWheel> {tk::SpinStep %W [expr {%D > 0 ? "up" : "down"}]}
    bind $::tk::c <Button-1> "tk::SpinPress %W %x %y\n[bind $::tk::c <Button-1>]"
    bind $::tk::c <Double-Button-1> "tk::SpinPress %W %x %y\n[bind $::tk::c <Double-Button-1>]"
    bind $::tk::c <B1-Motion> "if {\$tk::Priv(spin) ne {}} break\n[bind $::tk::c <B1-Motion>]"
}
unset ::tk::c
bind TSpinbox <<Increment>> {ttk::spinbox::Spin %W 1}
bind TSpinbox <<Decrement>> {ttk::spinbox::Spin %W -1}
bind TSpinbox <Destroy> {unset -nocomplain ttk::spinbox::Last(%W)}

# ----------------------------------------------------------------- Scale

# 溝を押すとその位置へ移り、そのままドラッグできる。
proc ::tk::ScalePress {w x y} {
    if {[FocusOK $w]} {focus $w}
    set part [$w identify $x $y]
    set ::tk::Priv(scale) [expr {$part eq "" ? "" : $w}]
    set ::tk::Priv(scaleX) 0
    set ::tk::Priv(scaleY) 0
    if {$part eq "slider"} {
        lassign [$w coords] sx sy
        set ::tk::Priv(scaleX) [expr {$x - $sx}]
        set ::tk::Priv(scaleY) [expr {$y - $sy}]
    } elseif {$part ne ""} {
        $w set [$w get $x $y]
    }
}

proc ::tk::ScaleDrag {w x y} {
    if {$::tk::Priv(scale) ne $w} return
    $w set [$w get [expr {$x - $::tk::Priv(scaleX)}] [expr {$y - $::tk::Priv(scaleY)}]]
}

# dirが正ならto、負ならfromの側へ動かす。
proc ::tk::ScaleStep {w dir {big 0}} {
    set from [$w cget -from]
    set to [$w cget -to]
    set range [expr {abs($to - $from)}]
    if {[winfo class $w] eq "TScale"} {
        set step [expr {$big ? $range / 10.0 : min(1.0, $range / 20.0)}]
    } else {
        set step [$w cget -resolution]
        if {$step <= 0} {set step [expr {$range / double(max(1, [$w cget -length]))}]}
        if {$big} {
            set b [expr {abs([$w cget -bigincrement])}]
            set step [expr {max($step, $b > 0 ? $b : $range / 10.0)}]
        }
    }
    if {$to < $from} {set step [expr {-$step}]}
    $w set [expr {[$w get] + $dir * $step}]
}

foreach ::tk::c {Scale TScale} {
    bind $::tk::c <Button-1> {tk::ScalePress %W %x %y}
    bind $::tk::c <B1-Motion> {tk::ScaleDrag %W %x %y}
    foreach {::tk::k ::tk::d} {Left -1 Up -1 Right 1 Down 1} {
        bind $::tk::c <$::tk::k> "tk::ScaleStep %W $::tk::d"
        bind $::tk::c <Control-$::tk::k> "tk::ScaleStep %W $::tk::d 1"
    }
    bind $::tk::c <Home> {%W set [%W cget -from]}
    bind $::tk::c <End> {%W set [%W cget -to]}
}
unset ::tk::c ::tk::k ::tk::d

# ----------------------------------------------------------- Progressbar

namespace eval ::ttk::progressbar {}

proc ::ttk::progressbar::start {w {interval 50}} {
    variable Timer
    if {![info exists Timer($w)]} {Tick $w $interval}
}

proc ::ttk::progressbar::Tick {w interval} {
    variable Timer
    set Timer($w) [after $interval [list ::ttk::progressbar::Tick $w $interval]]
    $w step
}

proc ::ttk::progressbar::Cancel w {
    variable Timer
    if {[info exists Timer($w)]} {after cancel $Timer($w); unset Timer($w)}
}

proc ::ttk::progressbar::stop w {
    Cancel $w
    $w configure -value 0
}

bind TProgressbar <Destroy> {ttk::progressbar::Cancel %W}

# ----------------------------------------------------------- Panedwindow

proc ::tk::PanedPress {w x y} {
    set ::tk::Priv(sash) [lindex [$w identify $x $y] 0]
    if {$::tk::Priv(sash) eq ""} return
    set ::tk::Priv(sashOff) [expr {[PanedPos $w $x $y] - [PanedSash $w]}]
}
proc ::tk::PanedPos {w x y} {expr {[string match h* [$w cget -orient]] ? $x : $y}}
proc ::tk::PanedSash {w args} {
    set i $::tk::Priv(sash)
    if {[winfo class $w] eq "TPanedwindow"} {return [$w sashpos $i {*}$args]}
    if {[llength $args]} {return [$w sash place $i {*}$args {*}$args]}
    PanedPos $w {*}[$w sash coord $i]
}
proc ::tk::PanedDrag {w x y} {
    if {$::tk::Priv(sash) eq ""} return
    # 押している間に区画が減ると、境界も無くなる。
    if {$::tk::Priv(sash) >= [llength [$w panes]] - 1} return
    PanedSash $w [expr {[PanedPos $w $x $y] - $::tk::Priv(sashOff)}]
}
foreach ::tk::c {Panedwindow TPanedwindow} {
    bind $::tk::c <Button-1> {tk::PanedPress %W %x %y}
    bind $::tk::c <B1-Motion> {tk::PanedDrag %W %x %y}
    bind $::tk::c <ButtonRelease-1> {set tk::Priv(sash) {}}
}
unset ::tk::c

# -------------------------------------------------------------- Notebook

namespace eval ::ttk::notebook {}

# タブを選び、その中の最初のウィジェットへ移る。見出しにフォーカスがあるときは留まる。
proc ::ttk::notebook::ActivateTab {w tab} {
    set old [$w select]
    $w select $tab
    set new [$w select]
    if {[focus] eq $w || $new eq ""} return
    if {$new ne $old} {
        update idletasks
        if {![winfo exists $w]} return
        foreach c [::tk::FocusOrder $new] {
            if {[::tk::FocusOK $c]} {focus $c; return}
        }
    }
    focus $w
}

proc ::ttk::notebook::Press {w x y} {
    set i [$w index @$x,$y]
    if {$i ne "" && [$w instate !disabled]} {ActivateTab $w $i}
}

proc ::ttk::notebook::CycleTab {w step} {
    set n [$w index end]
    set at [$w index current]
    if {$at eq "" || [$w instate disabled]} return
    for {set k 1} {$k < $n} {incr k} {
        set i [expr {($at + $k * $step) % $n}]
        if {[$w tab $i -state] eq "normal"} {ActivateTab $w $i; return}
    }
}

# ノートブックの中のどこからでも、Ctrl+PageUp/PageDownとAlt+下線の文字でタブを切り替える。
proc ::ttk::notebook::enableTraversal w {
    variable traversal
    set top [winfo toplevel $w]
    if {![info exists traversal($top)]} {
        foreach {key step} {Control-Next 1 Control-Prior -1 Control-Tab 1 Control-Shift-Tab -1} {
            bind $top <$key> +[list ::ttk::notebook::Traverse %W $step]
        }
        bind $top <Alt-Key> +[list ::ttk::notebook::Mnemonic $top %A]
        bind $top <Destroy> +[list ::ttk::notebook::Forget $top %W]
    }
    lappend traversal($top) $w
}

proc ::ttk::notebook::Forget {top w} {
    variable traversal
    if {$w eq $top} {unset -nocomplain traversal($top)}
}

proc ::ttk::notebook::Traverse {w step} {
    variable traversal
    set top [winfo toplevel $w]
    for {} {$w ne $top} {set w [winfo parent $w]} {
        if {[info exists traversal($top)] && $w in $traversal($top)} {
            CycleTab $w $step
            return -code break
        }
    }
}

proc ::ttk::notebook::Mnemonic {top char} {
    variable traversal
    if {$char eq "" || ![info exists traversal($top)]} return
    foreach nb $traversal($top) {
        if {![winfo exists $nb] || ![winfo viewable $nb]} continue
        foreach tab [$nb tabs] {
            set u [$nb tab $tab -underline]
            if {$u >= 0 && [$nb tab $tab -state] eq "normal"
                    && [string equal -nocase $char [string index [$nb tab $tab -text] $u]]} {
                ActivateTab $nb $tab
                return -code break
            }
        }
    }
}

bind TNotebook <Button-1> {ttk::notebook::Press %W %x %y}
bind TNotebook <Right> {ttk::notebook::CycleTab %W 1; break}
bind TNotebook <Left> {ttk::notebook::CycleTab %W -1; break}
foreach {::tk::k ::tk::c} {Control-Tab 1 Control-Shift-Tab -1 Control-Next 1 Control-Prior -1} {
    bind TNotebook <$::tk::k> "ttk::notebook::CycleTab %W $::tk::c; break"
}
unset ::tk::k ::tk::c

# -------------------------------------------------------------- Treeview

namespace eval ::ttk::treeview {
    variable drag {}      ;# 押している見出し {resize|heading ウィジェット 列}
}

proc ::ttk::treeview::Choose {w item} {
    if {$item eq ""} return
    $w see $item
    $w focus $item
    if {[$w cget -selectmode] ne "none"} {$w selection set [list $item]}
}

# 表示されている順に、全ての項目を並べる。
proc ::ttk::treeview::Visible {w {parent {}}} {
    set r {}
    foreach i [$w children $parent] {
        lappend r $i
        if {[$w item $i -open]} {lappend r {*}[Visible $w $i]}
    }
    return $r
}

# フォーカスのある項目からitemまでを選択する。フォーカスは起点として動かさない。
proc ::ttk::treeview::Extend {w item} {
    if {$item eq ""} return
    set all [Visible $w]
    set a [lsearch -exact $all [$w focus]]
    set b [lsearch -exact $all $item]
    if {[$w cget -selectmode] ne "extended" || $a < 0 || $b < 0} {Choose $w $item; return}
    $w selection set [lrange $all [expr {min($a, $b)}] [expr {max($a, $b)}]]
    $w see $item
}

# 起点とは反対側の端を1行動かす。
proc ::ttk::treeview::ExtendBy {w step} {
    set all [Visible $w]
    set a [lsearch -exact $all [$w focus]]
    if {$a < 0} {Move $w $step; return}
    set end $a
    foreach i [$w selection] {
        set k [lsearch -exact $all $i]
        if {abs($k - $a) > abs($end - $a)} {set end $k}
    }
    Extend $w [lindex $all [expr {max(0, min([llength $all] - 1, $end + $step))}]]
}

proc ::ttk::treeview::Toggle {w item} {
    if {$item eq ""} return
    if {[$w cget -selectmode] eq "extended"} {$w selection toggle [list $item]} else {Choose $w $item}
}

proc ::ttk::treeview::Open {w item open} {
    if {$item eq "" || ![llength [$w children $item]]} return
    $w focus $item
    if {$open} {event generate $w <<TreeviewOpen>>}
    if {![winfo exists $w] || ![$w exists $item]} return
    $w item $item -open $open
    if {!$open} {event generate $w <<TreeviewClose>>}
}

proc ::ttk::treeview::Switch {w item} {
    if {$item ne ""} {Open $w $item [expr {![$w item $item -open]}]}
}

# 表示順で隣の項目。端ではitemのまま。
proc ::ttk::treeview::Neighbor {w item step} {
    if {$step < 0} {
        set i [$w prev $item]
        if {$i eq ""} {
            set i [$w parent $item]
            return [expr {$i eq "" ? $item : $i}]
        }
        while {[$w item $i -open] && [llength [set c [$w children $i]]]} {set i [lindex $c end]}
        return $i
    }
    if {[$w item $item -open] && [llength [set c [$w children $item]]]} {return [lindex $c 0]}
    for {set i $item} {$i ne ""} {set i [$w parent $i]} {
        if {[set n [$w next $i]] ne ""} {return $n}
    }
    return $item
}

# 表示順でstep行動く。まだどこにもいなければ、最初の項目から始める。
proc ::ttk::treeview::Move {w step} {
    if {abs($step) == 1 && [set item [$w focus]] ne ""} {Choose $w [Neighbor $w $item $step]; return}
    set all [Visible $w]
    set at [lsearch -exact $all [$w focus]]
    set to [expr {$at < 0 ? 0 : max(0, min([llength $all] - 1, $at + $step))}]
    Choose $w [lindex $all $to]
}

proc ::ttk::treeview::Page w {
    lassign [$w yview] a b
    expr {max(1, round(($b - $a) * [llength [Visible $w]]) - 1)}
}

proc ::ttk::treeview::Horizontal {w dir} {
    set item [$w focus]
    if {$item eq ""} {Move $w 0; return}
    set open [expr {[$w item $item -open] && [llength [$w children $item]]}]
    if {$dir eq "right"} {
        if {$open} {Choose $w [lindex [$w children $item] 0]} else {Open $w $item 1}
    } elseif {$open} {
        Open $w $item 0
    } else {
        Choose $w [$w parent $item]
    }
}

proc ::ttk::treeview::Press {w x y} {
    variable drag
    set drag {}
    if {[$w instate disabled]} return
    if {[::tk::FocusOK $w]} {focus $w}
    switch -- [$w identify region $x $y] {
        separator {set drag [list resize $w [$w identify column $x $y]]}
        heading {
            set drag [list heading $w [$w identify column $x $y]]
            $w heading [lindex $drag 2] state pressed
        }
        tree - cell {
            set item [$w identify item $x $y]
            Choose $w $item
            if {[winfo exists $w] && [string match *indicator [$w identify element $x $y]]} {Switch $w $item}
        }
    }
}

proc ::ttk::treeview::Drag {w x y} {
    variable drag
    lassign $drag mode tv col
    if {$tv ne $w} return
    if {$mode eq "resize"} {
        $w drag $col $x
    } else {
        set on [expr {[$w identify region $x $y] eq "heading" && [$w identify column $x $y] eq $col}]
        $w heading $col state [expr {$on ? "pressed" : "!pressed"}]
    }
}

proc ::ttk::treeview::Release w {
    variable drag
    lassign $drag mode tv col
    set drag {}
    if {$tv ne $w} return
    if {$mode eq "resize"} {$w drop; return}
    set hit [expr {"pressed" in [$w heading $col state]}]
    $w heading $col state !pressed
    if {$hit} {uplevel #0 [$w heading $col -command]}
}

proc ::ttk::treeview::Double {w x y} {
    if {[$w instate disabled]} return
    set item [$w identify row $x $y]
    # 開閉の印は、1回押すごとに切り替わる。
    if {$item eq "" || [string match *indicator [$w identify element $x $y]]} {Press $w $x $y} else {Switch $w $item}
}

bind Treeview <Button-1> {ttk::treeview::Press %W %x %y}
bind Treeview <B1-Motion> {ttk::treeview::Drag %W %x %y}
bind Treeview <ButtonRelease-1> {ttk::treeview::Release %W}
bind Treeview <Double-Button-1> {ttk::treeview::Double %W %x %y}
bind Treeview <Shift-Button-1> {ttk::treeview::Extend %W [%W identify row %x %y]}
bind Treeview <<ToggleSelection>> {ttk::treeview::Toggle %W [%W identify row %x %y]}
bind Treeview <MouseWheel> {%W yview scroll [expr {-%D / 40}] units}
bind Treeview <Shift-MouseWheel> {%W xview scroll [expr {-%D / 40}] units}
bind Treeview <Up> {ttk::treeview::Move %W -1}
bind Treeview <Down> {ttk::treeview::Move %W 1}
bind Treeview <Prior> {ttk::treeview::Move %W -[ttk::treeview::Page %W]}
bind Treeview <Next> {ttk::treeview::Move %W [ttk::treeview::Page %W]}
bind Treeview <Home> {ttk::treeview::Choose %W [lindex [%W children {}] 0]}
bind Treeview <End> {ttk::treeview::Choose %W [lindex [ttk::treeview::Visible %W] end]}
bind Treeview <Shift-Up> {ttk::treeview::ExtendBy %W -1}
bind Treeview <Shift-Down> {ttk::treeview::ExtendBy %W 1}
bind Treeview <Left> {ttk::treeview::Horizontal %W left}
bind Treeview <Right> {ttk::treeview::Horizontal %W right}
bind Treeview <Return> {ttk::treeview::Switch %W [%W focus]}
bind Treeview <space> {ttk::treeview::Switch %W [%W focus]}
bind Treeview <Control-space> {ttk::treeview::Toggle %W [%W focus]}
bind Treeview <<SelectAll>> {
    if {[%W cget -selectmode] eq "extended"} {%W selection set [ttk::treeview::Visible %W]}
}

# ------------------------------------------------------------------ Menu
#
# 開いているメニューをPriv(menus)に外側から順に持つ。メニューバーから開いたときは、
# 先頭がメニューバーになる。開いている間は先頭がグラブし、どこを押しても画面座標で判断する。

set ::tk::Priv(menus) {}

proc ::tk::MenuPush {menu script} {
    variable Priv
    if {[catch {uplevel #0 $script} msg opts]} {
        MenuEnd
        return -options $opts $msg
    }
    if {![winfo exists $menu] || ![winfo ismapped $menu]} {return 0}
    lappend Priv(menus) $menu
    if {[llength $Priv(menus)] == 1} {grab set $menu}
    focus $menu
    return 1
}

proc ::tk::MenuStart {owner menu script} {
    variable Priv
    MenuEnd
    set Priv(menuFocus) [focus]
    set Priv(menuGrab) [grab current]
    set Priv(menuOwner) $owner
    set Priv(menuMoved) 0
    if {![MenuPush $menu $script]} {MenuEnd; return 0}
    if {$owner ne ""} {ButtonPressed $owner 1}
    return 1
}

# 先頭からn個を残して閉じる。
proc ::tk::MenuTrim n {
    variable Priv
    foreach m [lreverse [lrange $Priv(menus) $n end]] {
        if {![winfo exists $m]} continue
        $m activate none
        $m unpost
    }
    set Priv(menus) [lrange $Priv(menus) 0 $n-1]
    set last [lindex $Priv(menus) end]
    if {$last ne "" && [winfo exists $last]} {focus $last}
}

proc ::tk::MenuEnd {} {
    variable Priv
    if {![info exists Priv(menuOwner)]} return
    set grab [lindex $Priv(menus) 0]
    MenuTrim 0
    if {$grab ne "" && [winfo exists $grab]} {grab release $grab}
    lassign [list $Priv(menuOwner) $Priv(menuFocus) $Priv(menuGrab)] owner focus grab
    unset Priv(menuOwner) Priv(menuFocus) Priv(menuGrab)
    if {$owner ne "" && [winfo exists $owner]} {ButtonPressed $owner 0}
    if {$grab ne "" && [winfo exists $grab]} {catch {grab set $grab}}
    if {$focus ne "" && [winfo exists $focus]} {focus $focus}
}

proc ::tk::IsMenubar m {expr {[winfo class $m] eq "Menubar"}}

# 画面座標にある、開いているメニュー。
proc ::tk::MenuAt {X Y} {
    variable Priv
    foreach m [lreverse $Priv(menus)] {
        if {[winfo exists $m] && [winfo ismapped $m]
                && [Inside $m [expr {$X - [winfo rootx $m]}] [expr {$Y - [winfo rooty $m]}]]} {return $m}
    }
    return
}

proc ::tk::MenuIndexAt {m X Y} {
    $m index @[expr {$X - [winfo rootx $m]}],[expr {$Y - [winfo rooty $m]}]
}

proc ::tk::MenuActivate {m index} {
    variable Priv
    if {[$m index active] eq $index} return
    MenuTrim [expr {[lsearch -exact $Priv(menus) $m] + 1}]
    $m activate $index
    event generate $m <<MenuSelect>>
}

# 項目の下位メニューを開く。firstが真なら最初の項目を選んでおく。
proc ::tk::MenuCascade {m index {first 0}} {
    variable Priv
    if {[$m type $index] ne "cascade" || [$m entrycget $index -state] eq "disabled"} {return 0}
    set sub [$m entrycget $index -menu]
    if {$sub eq "" || ![winfo exists $sub]} {return 0}
    set at [lsearch -exact $Priv(menus) $m]
    if {[lindex $Priv(menus) $at+1] ne $sub} {
        MenuTrim [expr {$at + 1}]
        if {$sub in $Priv(menus) || ![MenuPush $sub [list $m postcascade $index]]} {return 0}
    }
    if {$first && [$sub index active] eq "none"} {MenuStep $sub 1}
    return 1
}

# 次の選べる項目へ移る。端まで行ったら反対側に回る。
proc ::tk::MenuStep {m step} {
    set n [$m index end]
    if {$n eq "none"} return
    incr n
    set i [$m index active]
    if {$i eq "none"} {set i [expr {$step > 0 ? -1 : $n}]}
    for {set k 0} {$k < $n} {incr k} {
        set i [expr {($i + $step + $n) % $n}]
        if {[$m type $i] in {separator tearoff} || [$m entrycget $i -state] eq "disabled"} continue
        MenuActivate $m $i
        return
    }
}

proc ::tk::MenuInvoke {m index} {
    if {$index eq "none" || [$m type $index] in {separator tearoff}
            || [$m entrycget $index -state] eq "disabled"} return
    if {[$m type $index] eq "cascade"} {
        MenuCascade $m $index 1
        return
    }
    MenuEnd
    if {[winfo exists $m]} {uplevel #0 [list $m invoke $index]}
}

# キーはグラブしているメニューに届くため、最も内側のメニューを対象にする。
proc ::tk::MenuInvokeActive {} {
    variable Priv
    set m [lindex $Priv(menus) end]
    if {$m ne "" && [winfo exists $m]} {MenuInvoke $m [$m index active]}
}

proc ::tk::MenuTrack {X Y} {
    variable Priv
    set m [MenuAt $X $Y]
    if {$m eq ""} {
        # 外に出たら選択を外す。下位メニューを開いている項目はそのままにする。
        set last [lindex $Priv(menus) end]
        if {$last ne "" && [winfo exists $last] && ![IsMenubar $last]} {$last activate none}
        return
    }
    set i [MenuIndexAt $m $X $Y]
    if {$i eq "none"} return
    MenuActivate $m $i
    if {[winfo exists $m]} {MenuCascade $m $i}
}

proc ::tk::MenuPress {w X Y} {
    variable Priv
    if {![llength $Priv(menus)]} {
        if {![IsMenubar $w] || ![MenuStart "" $w {}]} return
    }
    set Priv(menuMoved) 0
    set m [MenuAt $X $Y]
    if {$m eq ""} {MenuEnd; return}
    set i [MenuIndexAt $m $X $Y]
    # メニューバーの空いた場所や、開いている項目をもう一度押したら閉じる。
    if {[IsMenubar $m] && ($i eq "none" || [llength $Priv(menus)] > 1 && $i eq [$m index active])} {
        MenuEnd
        return
    }
    MenuTrack $X $Y
}

proc ::tk::MenuMotion {X Y} {
    variable Priv
    if {![llength $Priv(menus)]} return
    set Priv(menuMoved) 1
    MenuTrack $X $Y
}

proc ::tk::MenuRelease {X Y} {
    variable Priv
    if {![llength $Priv(menus)]} return
    set m [MenuAt $X $Y]
    if {$m eq ""} {
        set o $Priv(menuOwner)
        if {$Priv(menuMoved) && !($o ne "" && [winfo exists $o]
                && [Inside $o [expr {$X - [winfo rootx $o]}] [expr {$Y - [winfo rooty $o]}]])} MenuEnd
        return
    }
    set i [MenuIndexAt $m $X $Y]
    if {$i ne "none" && [$m type $i] ne "cascade"} {MenuInvoke $m $i}
}

proc ::tk::MenuKey {w dir} {
    variable Priv
    set n [llength $Priv(menus)]
    if {!$n} return
    set m [lindex $Priv(menus) end]
    set active [$m index active]
    set bar [expr {[IsMenubar [lindex $Priv(menus) 0]] ? [lindex $Priv(menus) 0] : ""}]
    if {$m eq $bar} {
        switch -- $dir {
            left {MenuStep $m -1}
            right {MenuStep $m 1}
            default {if {$active ne "none"} {MenuCascade $m $active 1}}
        }
        return
    }
    switch -- $dir {
        up {MenuStep $m -1}
        down {MenuStep $m 1}
        left - right {
            if {$dir eq "right" && $active ne "none" && [MenuCascade $m $active 1]} return
            if {$dir eq "left" && ($n > 2 || $n == 2 && $bar eq "")} {MenuTrim [expr {$n - 1}]; return}
            if {$bar eq ""} return
            # メニューバーの隣の項目を開く。
            MenuTrim 1
            MenuStep $bar [expr {$dir eq "left" ? -1 : 1}]
            MenuCascade $bar [$bar index active] 1
        }
    }
}

proc ::tk::MenuEscape {} {
    variable Priv
    if {[llength $Priv(menus)] <= 1} MenuEnd else {MenuTrim [expr {[llength $Priv(menus)] - 1}]}
}

# 下線付きの文字で項目を探す。
proc ::tk::MenuFind {m char} {
    set n [$m index end]
    if {$n eq "none" || $char eq ""} {return none}
    for {set i 0} {$i <= $n} {incr i} {
        if {[$m type $i] in {separator tearoff} || [$m entrycget $i -state] eq "disabled"} continue
        set u [$m entrycget $i -underline]
        if {$u >= 0 && [string equal -nocase $char [string index [$m entrycget $i -label] $u]]} {return $i}
    }
    return none
}

proc ::tk::MenuChar {char} {
    variable Priv
    set m [lindex $Priv(menus) end]
    if {$m eq ""} return
    set i [MenuFind $m $char]
    if {$i eq "none"} return
    MenuActivate $m $i
    MenuInvoke $m $i
}

foreach ::tk::c {Menu Menubar} {
    bind $::tk::c <Button-1> {tk::MenuPress %W %X %Y}
    bind $::tk::c <B1-Motion> {tk::MenuMotion %X %Y}
    bind $::tk::c <ButtonRelease-1> {tk::MenuRelease %X %Y}
    bind $::tk::c <Up> {tk::MenuKey %W up}
    bind $::tk::c <Down> {tk::MenuKey %W down}
    bind $::tk::c <Left> {tk::MenuKey %W left}
    bind $::tk::c <Right> {tk::MenuKey %W right}
    bind $::tk::c <Return> {tk::MenuInvokeActive}
    bind $::tk::c <space> {tk::MenuInvokeActive}
    bind $::tk::c <Escape> {tk::MenuEscape}
    # 開いたまま破棄されたら、残りも閉じてグラブとフォーカスを戻す。
    bind $::tk::c <Destroy> {if {"%W" in $::tk::Priv(menus)} tk::MenuEnd}
    bind $::tk::c <Key> {tk::MenuChar %A}
    bind $::tk::c <Alt-Key> {tk::MenuChar %A; break}
    # メニューの上では、フォーカスの移動や「窓を閉じる」をメニューを閉じる操作とみなす。
    foreach ::tk::k {<Control-c> <F10> <Tab> <Shift-Tab>} {
        bind $::tk::c $::tk::k {tk::MenuEnd; break}
    }
}
unset ::tk::c ::tk::k

proc tk_popup {menu x y {entry ""}} {
    if {[::tk::MenuStart "" $menu [list $menu post $x $y]] && $entry ne ""} {$menu activate $entry}
}

# ウィンドウのあるトップレベルのメニューバー。
proc ::tk::MenubarOf w {
    foreach c [winfo children [winfo toplevel $w]] {
        if {[IsMenubar $c]} {return $c}
    }
    return
}

proc ::tk::MenuButtons w {
    set found {}
    foreach c [winfo children $w] {
        if {[winfo toplevel $c] eq $c} continue
        if {[winfo class $c] in {Menubutton TMenubutton} && [winfo viewable $c] && ![ButtonDisabled $c]} {
            lappend found $c
        }
        lappend found {*}[MenuButtons $c]
    }
    return $found
}

proc ::tk::FirstMenu w {
    set bar [MenubarOf $w]
    if {$bar ne ""} {
        if {[MenuStart "" $bar {}]} {MenuStep $bar 1}
        return
    }
    set mb [lindex [MenuButtons [winfo toplevel $w]] 0]
    if {$mb ne ""} {MbPost $mb 1}
}

proc ::tk::TraverseToMenu {w char} {
    set bar [MenubarOf $w]
    if {$bar ne "" && [set i [MenuFind $bar $char]] ne "none"} {
        if {![MenuStart "" $bar {}]} return
        MenuActivate $bar $i
        MenuInvoke $bar $i
        return
    }
    foreach mb [MenuButtons [winfo toplevel $w]] {
        set u [$mb cget -underline]
        if {$char ne "" && $u >= 0 && [string equal -nocase $char [string index [$mb cget -text] $u]]} {
            MbPost $mb 1
            return
        }
    }
}

bind all <F10> {tk::FirstMenu %W}
bind all <Alt-Key> {tk::TraverseToMenu %W %A}

# ------------------------------------------------------------- Menubutton

proc ::tk::MbPost {w {first 0}} {
    if {[ButtonDisabled $w]} return
    set menu [$w cget -menu]
    if {$menu eq "" || ![winfo exists $menu]} return
    set x [winfo rootx $w]
    set y [winfo rooty $w]
    set mw [winfo reqwidth $menu]
    set mh [winfo reqheight $menu]
    set dir [$w cget -direction]
    set below [expr {$y + [winfo height $w]}]
    switch -- $dir {
        left {incr x -$mw}
        right {incr x [winfo width $w]}
        flush {}
        default {
            # 入り切らないときは反対側に開く。
            set fitsBelow [expr {$below + $mh <= [winfo screenheight $w]}]
            set fitsAbove [expr {$y >= $mh}]
            if {$fitsAbove && ($dir eq "above" || !$fitsBelow)} {incr y -$mh} else {set y $below}
        }
    }
    if {[MenuStart $w $menu [list $menu post $x $y]] && $first} {MenuStep $menu 1}
}

foreach ::tk::c {Menubutton TMenubutton} {
    bind $::tk::c <Button-1> {tk::MbPost %W}
    bind $::tk::c <B1-Motion> {tk::MenuMotion %X %Y}
    bind $::tk::c <ButtonRelease-1> {tk::MenuRelease %X %Y}
    foreach ::tk::k {space Return Down} {bind $::tk::c <$::tk::k> {tk::MbPost %W 1}}
}
unset ::tk::c ::tk::k

proc tk_optionMenu {w varName first args} {
    upvar #0 $varName var
    if {![info exists var]} {set var $first}
    menubutton $w -textvariable $varName -menu $w.menu -relief raised -anchor c -indicatoron 1
    menu $w.menu -tearoff 0
    foreach v [list $first {*}$args] {
        $w.menu add radiobutton -label $v -variable $varName -value $v
    }
    return $w.menu
}

# ------------------------------------------------------------------ Text

proc ::tk::TextSetCursor {w index} {
    if {[$w compare $index == end]} {set index "end - 1 chars"}
    $w mark set insert $index
    $w tag remove sel 1.0 end
    $w see insert
    if {[$w cget -autoseparators]} {$w edit separator}
}

# 起点から指定位置までを選択する。起点は、選択が無ければ今のカーソル。
proc ::tk::TextSelectTo {w index} {
    set anchor tk::anchor$w
    if {[$w tag ranges sel] eq "" || $anchor ni [$w mark names]} {$w mark set $anchor insert}
    $w mark set insert $index
    $w tag remove sel 1.0 end
    if {[$w compare $anchor < insert]} {$w tag add sel $anchor insert} else {$w tag add sel insert $anchor}
    $w see insert
}
proc ::tk::TextKeySelect {w index} {TextSelectTo $w $index}

proc ::tk::TextInsert {w s} {
    if {$s eq "" || [$w cget -state] eq "disabled"} return
    set compound 0
    if {[$w tag ranges sel] ne ""} {
        # 選択の置き換えは、1回の取り消しで元に戻せるようにする。
        set compound [$w cget -autoseparators]
        if {$compound} {$w configure -autoseparators 0; $w edit separator}
        $w delete sel.first sel.last
    }
    $w insert insert $s
    if {$compound} {$w configure -autoseparators 1; $w edit separator}
    $w see insert
}

proc ::tk::TextKeyChar {w s} {
    if {$s ne "" && ![string is control -strict $s]} {TextInsert $w $s}
}

# 上下に続けて動く間は、短い行を通っても元の桁を覚えておく。
proc ::tk::TextUpDownLine {w n} {
    variable Priv
    set from [$w index insert]
    if {![info exists Priv(textGoal,$w)] || [lindex $Priv(textGoal,$w) 0] ne $from} {
        set Priv(textGoal,$w) [list $from $from]
    }
    set origin [lindex $Priv(textGoal,$w) 1]
    set lines [expr {[$w count -displaylines $origin $from] + $n}]
    set to [$w index "$origin + $lines display lines"]
    if {[$w compare $to == end]} {set to [$w index "end - 1 chars"]}
    if {[$w compare $to == $from] || [$w compare $to == "$origin display linestart"] && $lines < 0} {
        set to [$w index [expr {$n < 0 ? "$from display linestart" : "$from display lineend"}]]
        unset Priv(textGoal,$w)
        return $to
    }
    # 末尾や先頭で止まったら、そこからの桁を新しく覚える。
    if {[$w compare $to == "end - 1 chars"] || [$w compare $to == "$from display linestart"]} {set origin $to}
    set Priv(textGoal,$w) [list $to $origin]
    return $to
}

proc ::tk::TextPage {w n} {
    set uh [lindex [tuitk::pixelcell] 1]
    set rows [expr {max(1, ([winfo height $w] - 2 * [$w cget -pady]) / $uh - 2 * ([$w cget -bd] > 0) - 1)}]
    TextUpDownLine $w [expr {$n * $rows}]
}

proc ::tk::TextNextWord w {
    set i [$w search -regexp {\s\S} insert end]
    expr {$i eq "" ? "end - 1 chars" : "$i + 1 chars"}
}
proc ::tk::TextPrevWord w {
    set i [$w search -backwards -regexp {(^|\s)\S} insert 1.0]
    if {$i eq ""} {return 1.0}
    if {[string is space -strict [$w get $i]]} {return "$i + 1 chars"}
    return $i
}

# 段落の先頭(空行の次の行の、空白を除いた最初の文字)。
proc ::tk::TextParaStart {w pos} {
    if {[regexp -indices {^[ \t]+(.)} [$w get $pos "$pos lineend"] - i]} {
        return [$w index "$pos + [lindex $i 0] chars"]
    }
    return $pos
}
proc ::tk::TextNextPara w {
    set pos [$w index "insert linestart + 1 lines"]
    foreach blank {0 1} {
        while {([$w get $pos] eq "\n") == $blank} {
            if {[$w compare $pos >= "end - 1 chars"]} {return "end - 1 chars"}
            set pos [$w index "$pos + 1 lines"]
        }
    }
    TextParaStart $w $pos
}
proc ::tk::TextPrevPara w {
    set pos [$w index "insert linestart"]
    while 1 {
        if {$pos eq "1.0" || ([$w get "$pos - 1 lines"] eq "\n" && [$w get $pos] ne "\n")} {
            set at [TextParaStart $w $pos]
            if {$pos eq "1.0" || [$w compare $at != insert]} {return $at}
        }
        set pos [$w index "$pos - 1 lines"]
    }
}

proc ::tk::TextErase {w from to} {
    if {[$w tag ranges sel] ne ""} {
        $w delete sel.first sel.last
    } elseif {[$w compare $from < $to]} {
        $w delete $from $to
    }
    $w see insert
}

proc ::tk::TextCopy w {
    if {[$w tag ranges sel] eq ""} {return 0}
    clipboard clear
    clipboard append -- [$w get sel.first sel.last]
    return 1
}

proc tk_textCopy w {::tk::TextCopy $w; return}
# 切り取りと貼り付けは、前後の編集とは別に取り消せるようにする。
proc tk_textCut w {
    if {[$w cget -state] eq "disabled" || ![::tk::TextCopy $w]} return
    if {[$w cget -autoseparators]} {$w edit separator}
    $w delete sel.first sel.last
    if {[$w cget -autoseparators]} {$w edit separator}
}
proc tk_textPaste w {
    if {[$w cget -state] eq "disabled" || [catch {clipboard get} s]} return
    if {[$w cget -autoseparators]} {$w edit separator}
    ::tk::TextInsert $w $s
    if {[$w cget -autoseparators]} {$w edit separator}
}

proc ::tk::TextDown {w x y} {
    variable Priv
    if {[FocusOK $w] || [$w cget -state] eq "disabled"} {focus $w}
    TextSetCursor $w @$x,$y
    $w mark set tk::anchor$w insert
    set Priv(textUnit) char
}

proc ::tk::TextDrag {w x y} {
    variable Priv
    if {![info exists Priv(textUnit)]} return
    if {$y < 0} {$w yview scroll -1 units} elseif {$y >= [winfo height $w]} {$w yview scroll 1 units}
    set at [$w index @$x,$y]
    set a [$w index tk::anchor$w]
    if {[$w compare $at < $a]} {set from $at; set to $a} else {set from $a; set to $at}
    switch -- $Priv(textUnit) {
        word {set from [$w index "$from wordstart"]; set to [$w index "$to wordend"]}
        line {set from [$w index "$from linestart"]; set to [$w index "$to lineend + 1 chars"]}
    }
    $w tag remove sel 1.0 end
    $w tag add sel $from $to
    $w mark set insert [expr {[$w compare $at < $a] ? $from : $to}]
}

proc ::tk::TextUnit {w x y unit} {
    variable Priv
    set Priv(textUnit) $unit
    TextDrag $w $x $y
}

bind Text <Key> {tk::TextKeyChar %W %A}
bind Text <Control-Key> {# nothing}
bind Text <Alt-Key> {# nothing}
bind Text <Escape> {# nothing}
bind Text <Return> {tk::TextInsert %W \n; if {[%W cget -autoseparators]} {%W edit separator}}
bind Text <Tab> {if {[%W cget -state] ne "disabled"} {tk::TextInsert %W \t; break}}
bind Text <Control-Tab> {focus [tk_focusNext %W]}
bind Text <BackSpace> {tk::TextErase %W "insert - 1 chars" insert}
bind Text <Delete> {tk::TextErase %W insert "insert + 1 chars"}
bind Text <Control-k> {
    if {[%W compare insert == "insert lineend"]} {%W delete insert} else {%W delete insert "insert lineend"}
}
foreach {::tk::k ::tk::c} {
    PrevChar {"insert - 1 chars"}             NextChar {"insert + 1 chars"}
    PrevLine {[tk::TextUpDownLine %W -1]}     NextLine {[tk::TextUpDownLine %W 1]}
    PrevWord {[tk::TextPrevWord %W]}          NextWord {[tk::TextNextWord %W]}
    PrevPara {[tk::TextPrevPara %W]}          NextPara {[tk::TextNextPara %W]}
    LineStart {"insert display linestart"}    LineEnd {"insert display lineend"}
} {
    bind Text <<$::tk::k>> "tk::TextSetCursor %W $::tk::c"
    bind Text <<Select$::tk::k>> "tk::TextSelectTo %W $::tk::c"
}
foreach {::tk::k ::tk::c} {
    Prior {[tk::TextPage %W -1]}              Next {[tk::TextPage %W 1]}
    Control-Home 1.0                          Control-End {"end - 1 chars"}
} {
    bind Text <$::tk::k> "tk::TextSetCursor %W $::tk::c"
    bind Text <Shift-$::tk::k> "tk::TextSelectTo %W $::tk::c"
}
unset ::tk::k ::tk::c
bind Text <<SelectAll>> {%W tag add sel 1.0 end}
bind Text <<Undo>> {catch {%W edit undo}}
bind Text <<Redo>> {catch {%W edit redo}}
bind Text <<Copy>> {tk_textCopy %W}
bind Text <<Cut>> {tk_textCut %W}
bind Text <<Paste>> {tk_textPaste %W}
bind Text <<SelectNone>> {%W tag remove sel 1.0 end}
bind Text <<Clear>> {catch {%W delete sel.first sel.last}}
bind Text <Button-1> {tk::TextDown %W %x %y}
bind Text <Shift-Button-1> {tk::TextSelectTo %W @%x,%y}
bind Text <B1-Motion> {tk::TextDrag %W %x %y}
bind Text <Double-Button-1> {tk::TextUnit %W %x %y word}
bind Text <Triple-Button-1> {tk::TextUnit %W %x %y line}
bind Text <ButtonRelease-1> {unset -nocomplain ::tk::Priv(textUnit)}
bind Text <MouseWheel> {%W yview scroll [expr {-%D / 40}] units}
bind Text <Destroy> {unset -nocomplain ::tk::Priv(textGoal,%W)}

# アプリケーションの中に持ち、OSのクリップボードにも書く。WindowsではOSのものを読み、
# それ以外では、アプリケーションの中のものか、端末から貼り付けられたものを読む。
proc clipboard {sub args} {
    variable ::tk::Priv
    if {[lindex $args 0] eq "-displayof"} {set args [lrange $args 2 end]}
    switch -- $sub {
        clear {unset -nocomplain Priv(clipboard); tuitk::clipboard set ""; return}
        append {
            while {[string match -* [lindex $args 0]] && [llength $args] > 1} {
                set opt [lindex $args 0]
                set args [lrange $args [expr {$opt eq "--" ? 1 : 2}] end]
            }
            append Priv(clipboard) [lindex $args 0]
            tuitk::clipboard set $Priv(clipboard)
            return
        }
        get {
            if {![catch {tuitk::clipboard get} s]} {return $s}
            if {![info exists Priv(clipboard)]} {
                return -code error "CLIPBOARD selection doesn't exist or form \"STRING\" not defined"
            }
            return $Priv(clipboard)
        }
        default {
            return -code error "bad option \"$sub\": must be append, clear, or get"
        }
    }
}

# 端末から貼り付けられた(bracketed paste)。中身はOSのクリップボードのものなので、そのまま置いて貼り付ける。
proc ::tk::TuiPaste text {
    variable ::tk::Priv
    set Priv(clipboard) $text
    set w [focus]
    if {$w ne "" && [winfo exists $w]} {event generate $w <<Paste>>}
}

# ------------------------------------------------- 受け付けるが効果のない設定

# オプションデータベースは未対応。多くのスクリプトが冒頭で呼ぶため、
# エラーにはせず読み飛ばす。
# 既にあるウィジェットのうち、色が初期値のままのものを変え、後から作るウィジェットの既定値にもする。
proc tk_setPalette args {
    if {[llength $args] == 1} {set new(background) [lindex $args 0]} else {array set new $args}
    if {![info exists new(background)]} {return -code error "must specify a background color"}
    lassign [winfo rgb . $new(background)] r g b
    if {![info exists new(foreground)]} {
        set new(foreground) [expr {$r + 1.5 * $g + 0.5 * $b > 100000 ? "black" : "white"}]
    }
    foreach o {activeForeground insertBackground selectForeground highlightColor} {
        if {![info exists new($o)]} {set new($o) $new(foreground)}
    }
    set darker [format #%02x%02x%02x [expr {9 * $r / 2560}] [expr {9 * $g / 2560}] [expr {9 * $b / 2560}]]
    foreach {o v} [list highlightBackground $new(background) selectBackground $darker troughColor $darker] {
        if {![info exists new($o)]} {set new($o) $v}
    }
    variable ::tk::Palette
    ::tk::Recolor . [array get new]
    foreach {o color} [array get new] {option add *$o $color widgetDefault}
    array set Palette [array get new]
}

proc ::tk::Recolor {w new} {
    variable Palette
    foreach {o color} $new {
        set opt -[string tolower $o]
        if {[catch {$w configure $opt} v] || [llength $v] < 5} continue
        if {[lindex $v 4] eq [lindex $v 3] || ([info exists Palette($o)] && [lindex $v 4] eq $Palette($o))} {
            $w configure $opt $color
        }
    }
    foreach c [winfo children $w] {::tk::Recolor $c $new}
}

# ------------------------------------------------------------ ttkのテーマ

namespace eval ::ttk {variable currentTheme default}

proc ::ttk::themes {{pattern *}} {
    set names {}
    foreach n [ttk::style theme names] {if {[string match $pattern $n]} {lappend names $n}}
    foreach n [package names] {
        if {[regexp {^ttk::theme::(.+)$} $n - t] && [string match $pattern $t] && $t ni $names} {lappend names $t}
    }
    return $names
}

proc ::ttk::setTheme theme {
    variable currentTheme
    if {$theme ni [ttk::style theme names]} {package require ttk::theme::$theme}
    ttk::style theme use $theme
    set currentTheme $theme
}

# 設定かテーマが変わった後に、まとめて1回呼ばれる。
proc ::ttk::ThemeChanged {} {
    set queue .
    while {[llength $queue]} {
        set next {}
        foreach w $queue {
            if {![winfo exists $w]} continue
            event generate $w <<ThemeChanged>>
            if {[winfo exists $w]} {lappend next {*}[winfo children $w]}
        }
        set queue $next
    }
}

# ------------------------------------------------------------ TSizegrip

bind TSizegrip <Button-1> {ttk::sizegrip::Press %W %X %Y}
bind TSizegrip <B1-Motion> {ttk::sizegrip::Drag %W %X %Y}
bind TSizegrip <ButtonRelease-1> {unset -nocomplain ttk::sizegrip::from}

namespace eval ::ttk::sizegrip {variable from}     ;# つかんだときの窓とポインタの状態

proc ::ttk::sizegrip::Press {w x y} {
    variable from
    set top [winfo toplevel $w]
    unset -nocomplain from
    # 最初の窓は画面全体に表示しているので、大きさを変えられない。
    if {$top eq "." || [$w instate disabled]} return
    lassign [wm resizable $top] rx ry
    if {[scan [wm geometry $top] %dx%d%d%d w h px py] != 4} return
    set from [list $top $x $y $rx $ry $w $h $px $py]
}

proc ::ttk::sizegrip::Drag {w x y} {
    variable from
    if {![info exists from]} return
    lassign $from top x0 y0 rx ry w h px py
    if {![winfo exists $top] || !($rx || $ry)} return
    lassign [wm minsize $top] mw mh
    set w [expr {$rx ? max($mw, $w + $x - $x0) : $w}]
    set h [expr {$ry ? max($mh, $h + $y - $y0) : $h}]
    wm geometry $top ${w}x$h+$px+$py
}

# ------------------------------------------------------------ ダイアログ

# $wを、閉じるまでほかの窓を操作できない窓として扱い、varに入った値を返す。途中で窓が消えたらcancelを返す。
proc ::tk::Modal {w focus var cancel} {
    upvar #0 $var result
    set oldFocus [focus]
    set oldGrab [grab current]
    set result ""
    bind $w <Destroy> "if {\[string equal %W [list $w]\]} {[list set $var $cancel]}"
    grab set $w
    focus $focus
    tkwait variable $var
    set value $result
    if {![winfo exists .]} {return $cancel}
    if {[winfo exists $w]} {destroy $w}
    if {$oldGrab ne "" && [winfo exists $oldGrab]} {catch {grab set $oldGrab}}
    if {$oldFocus ne "" && [winfo exists $oldFocus]} {focus $oldFocus}
    return $value
}

# 「-名前 値」の並びをarrayVarに入れる。初めから入っているものだけを受け付ける。
proc ::tk::ParseOptions {arrayVar argList} {
    upvar 1 $arrayVar o
    foreach {k v} $argList {
        if {![info exists o($k)]} {
            set names [lsort [array names o]]
            return -code error "bad option \"$k\": must be [join [lreplace $names end end "or [lindex $names end]"] {, }]"
        }
        set o($k) $v
    }
    if {[llength $argList] % 2} {return -code error "value for \"$k\" missing"}
}

proc tk_messageBox args {
    variable ::tk::Priv
    array set o {
        -default "" -detail "" -icon info -message "" -parent . -title "" -type ok -command ""
    }
    ::tk::ParseOptions o $args
    array set types {
        ok {ok} okcancel {ok cancel} yesno {yes no} yesnocancel {yes no cancel}
        retrycancel {retry cancel} abortretryignore {abort retry ignore}
    }
    if {![info exists types($o(-type))]} {
        return -code error "bad -type value \"$o(-type)\": must be [join [lsort [array names types]] {, }]"
    }
    set names $types($o(-type))
    if {$o(-default) eq ""} {set o(-default) [lindex $names 0]}
    if {$o(-default) ni $names} {
        return -code error "bad -default value \"$o(-default)\": must be [join $names {, }]"
    }
    set cancel [expr {"cancel" in $names ? "cancel" : "no" in $names ? "no" : [lindex $names end]}]

    set w [expr {$o(-parent) eq "." ? "" : $o(-parent)}].__tk__messagebox
    destroy $w
    toplevel $w -class Dialog -padx 1u
    wm transient $w [winfo toplevel $o(-parent)]   ;# タスクバーに並べず、閉じるボタンだけにする
    wm title $w [expr {$o(-title) eq "" ? [string totitle $o(-icon)] : $o(-title)}]
    wm resizable $w 0 0
    wm protocol $w WM_DELETE_WINDOW [list set ::tk::Priv(dialog) $cancel]
    # 本文が画面に収まらなくてもボタンが隠れないよう、先に下端へ配置する。
    frame $w.b
    pack $w.b -side bottom -pady 1u
    set wrap [expr {max(20, min(60, [winfo screenwidth .] / [lindex [tuitk::pixelcell] 0] - 8))}]u
    label $w.msg -text $o(-message) -wraplength $wrap -justify left -font TkCaptionFont
    pack $w.msg -side top -anchor w -padx 1u -pady {1u 0}
    if {$o(-detail) ne ""} {
        label $w.detail -text $o(-detail) -wraplength $wrap -justify left
        pack $w.detail -side top -anchor w -padx 1u -pady {1u 0}
    }
    foreach n $names {
        button $w.b.$n -text [string totitle $n] -width 6 \
            -command [list set ::tk::Priv(dialog) $n]
        pack $w.b.$n -side left -padx 1u
        bind $w.b.$n <Left> {focus [tk_focusPrev %W]}
        bind $w.b.$n <Right> {focus [tk_focusNext %W]}
    }
    bind $w <Escape> [list set ::tk::Priv(dialog) $cancel]

    set result [::tk::Modal $w $w.b.$o(-default) ::tk::Priv(dialog) $cancel]
    if {$o(-command) ne ""} {uplevel #0 $o(-command) [list $result]}
    return $result
}

# ---------------------------------------------------------- ファイルの選択

namespace eval ::tk::dialog::file {
    variable showHiddenBtn 1      ;# 隠しファイルを表示するかを選ぶ欄を出すか
    variable showHiddenVar 0      ;# 隠しファイルを表示するか
    variable last                 ;# 最後に開いていた場所
    array set last {file "" dir ""}
}

proc tk_getOpenFile args {::tk::dialog::file::Run open $args}
proc tk_getSaveFile args {::tk::dialog::file::Run save $args}
proc tk_chooseDirectory args {::tk::dialog::file::Run dir $args}

# -filetypesの値を {名前 {パターン ...}} の並びに直す。同じ名前のものはまとめる。
proc ::tk::dialog::file::Types list {
    set types {}
    foreach t $list {
        if {[llength $t] < 2 || [llength $t] > 3} {
            return -code error "bad file type \"$t\", should be \"typeName {extension ?extensions ...?} ?{macType ?macTypes ...?}?\""
        }
        set name [lindex $t 0]
        if {![dict exists $types $name]} {dict set types $name {}}
        foreach ext [lindex $t 1] {
            regsub {^[.]} $ext "*." ext
            if {$ext ne "" && $ext ni [dict get $types $name]} {dict lappend types $name $ext}
        }
    }
    return $types
}

proc ::tk::dialog::file::Run {type argList} {
    variable last
    variable showHiddenBtn
    set kind [expr {$type eq "dir" ? "dir" : "file"}]
    array set o {-initialdir "" -parent . -title ""}
    switch -- $type {
        dir {array set o {-mustexist 0}}
        open {array set o {-defaultextension "" -filetypes "" -initialfile "" -typevariable "" -multiple 0}}
        save {array set o {-defaultextension "" -filetypes "" -initialfile "" -typevariable "" -confirmoverwrite 1}}
    }
    ::tk::ParseOptions o $argList
    if {![winfo exists $o(-parent)]} {return -code error "bad window path name \"$o(-parent)\""}
    foreach k {-mustexist -multiple -confirmoverwrite} {
        if {[info exists o($k)] && ![string is boolean -strict $o($k)]} {
            return -code error "expected boolean value but got \"$o($k)\""
        }
    }
    if {$o(-title) eq ""} {
        set o(-title) [dict get {open Open save "Save As" dir "Choose Directory"} $type]
    }

    set w [expr {$o(-parent) eq "." ? "" : $o(-parent)}].__tk_${kind}dialog
    destroy $w
    upvar #0 ::tk::dialog::file::State$w d
    unset -nocomplain d
    array set d [array get o]
    array set d {path "" items {} shown {} chosen {} typed "" typedAt 0 filter *}
    set d(type) $type
    if {$type ne "dir"} {set d(types) [Types $o(-filetypes)]}

    lassign [tuitk::pixelcell] uw uh
    set rows [expr {max(3, min(14, [winfo screenheight .] / $uh - 12))}]
    set cols [expr {max(20, min(52, [winfo screenwidth .] / $uw - 32))}]
    toplevel $w -class [expr {$type eq "dir" ? "TkChooseDir" : "TkFDialog"}] -padx 1u
    wm transient $w [winfo toplevel $o(-parent)]   ;# タスクバーに並べず、閉じるボタンだけにする
    wm title $w $o(-title)
    wm protocol $w WM_DELETE_WINDOW [list ::tk::dialog::file::Cancel $w]
    bind $w <Escape> [list ::tk::dialog::file::Cancel $w]

    label $w.dirl -text Directory:
    ttk::combobox $w.dir -state readonly
    button $w.up -text Up -width 6 -command [list ::tk::dialog::file::Up $w]
    frame $w.f
    listbox $w.f.l -width $cols -height $rows -yscrollcommand [list $w.f.sb set] \
        -selectmode [expr {$type eq "open" && $o(-multiple) ? "extended" : "browse"}]
    ttk::scrollbar $w.f.sb -command [list $w.f.l yview]
    pack $w.f.sb -side right -fill y
    pack $w.f.l -side left -fill both -expand 1
    label $w.entl -text [expr {$type eq "dir" ? "Selection:" : "File name:"}]
    entry $w.ent
    button $w.ok -text [expr {$type eq "save" ? "Save" : $type eq "dir" ? "Ok" : "Open"}] -width 6 \
        -command [list ::tk::dialog::file::Ok $w]
    button $w.cancel -text Cancel -width 6 -command [list ::tk::dialog::file::Cancel $w]
    checkbutton $w.hidden -text "Show hidden" -variable ::tk::dialog::file::showHiddenVar \
        -command [list ::tk::dialog::file::Refresh $w]

    grid $w.dirl $w.dir $w.up -sticky ew -padx {0 1u}
    grid $w.f - - -sticky nsew
    grid $w.entl $w.ent $w.ok -sticky ew -padx {0 1u}
    set row 3
    if {$type ne "dir" && [dict size $d(types)]} {
        label $w.typel -text "File type:"
        ttk::combobox $w.type -state readonly
        foreach {name patterns} $d(types) {lappend labels "$name ([join $patterns ,])"}
        $w.type configure -values $labels
        grid $w.typel -row $row -column 0 -sticky ew -padx {0 1u}
        grid $w.type -row $row -column 1 -sticky ew -padx {0 1u}
        set i 0
        if {$o(-typevariable) ne ""} {
            upvar #0 $o(-typevariable) chosen
            if {[info exists chosen]} {set i [expr {max(0, [lsearch -exact [dict keys $d(types)] $chosen])}]}
        }
        $w.type current $i
        bind $w.type <<ComboboxSelected>> [list ::tk::dialog::file::SetType $w]
    } elseif {$showHiddenBtn} {
        grid $w.hidden -row $row -column 1 -sticky w
    }
    grid $w.cancel -row $row -column 2 -sticky ew -padx {0 1u}
    if {$showHiddenBtn && [winfo exists $w.type]} {grid $w.hidden -row [incr row] -column 1 -sticky w}
    grid columnconfigure $w 1 -weight 1
    grid rowconfigure $w 1 -weight 1

    bind $w.dir <<ComboboxSelected>> "::tk::dialog::file::Go [list $w] \[%W get\]"
    bind $w.f.l <<ListboxSelect>> [list ::tk::dialog::file::Browse $w]
    bind $w.f.l <Double-Button-1> "[list ::tk::dialog::file::Invoke $w]; break"
    bind $w.f.l <Return> "[list ::tk::dialog::file::Invoke $w]; break"
    bind $w.f.l <BackSpace> "[list ::tk::dialog::file::Up $w]; break"
    bind $w.f.l <Key> [list ::tk::dialog::file::TypeAhead $w %A]
    bind $w.ent <Return> "[list ::tk::dialog::file::Accept $w]; break"
    bind $w.ent <Down> "[list ::tk::dialog::file::ToList $w]; break"
    bind $w.ent <Tab> "if {\[::tk::dialog::file::Complete [list $w]\]} break"
    bind $w.ent <FocusIn> [list $w.f.l selection clear 0 end]

    set dir $last($kind)
    if {$o(-initialdir) ne "" && [file isdirectory $o(-initialdir)]} {set dir $o(-initialdir)}
    if {$dir eq "" || ![Readable $dir]} {set dir [pwd]}
    if {[winfo exists $w.type]} {SetType $w}
    Show $w $dir
    if {$type ne "dir"} {$w.ent insert 0 $o(-initialfile)}
    $w.ent selection range 0 end
    $w.ent icursor end

    set result [::tk::Modal $w $w.ent ::tk::dialog::file::State${w}(result) {}]
    if {$result ne "" && $type ne "dir" && $o(-typevariable) ne "" && [dict size $d(types)]} {
        uplevel #0 [list set $o(-typevariable) $d(typeName)]
    }
    if {[info exists d(path)]} {set last($kind) $d(path)}
    unset -nocomplain d
    # 定数の空文字列は、リストとして使われているとPythonで()になる。新しい文字列を返す。
    if {$result eq ""} {return [string trim " "]}
    return $result
}

proc ::tk::dialog::file::Cancel w {set ::tk::dialog::file::State${w}(result) {}}
proc ::tk::dialog::file::Finish {w value} {set ::tk::dialog::file::State${w}(result) $value}

proc ::tk::dialog::file::Warn {w message} {
    tk_messageBox -icon warning -parent $w -message $message
    if {[winfo exists $w.ent]} {
        $w.ent selection range 0 end
        $w.ent icursor end
    }
}

proc ::tk::dialog::file::Readable dir {
    expr {![catch {file isdirectory $dir} is] && $is && [file readable $dir] && [file executable $dir]}
}

# 「~」で始まる名前のファイルは、ホームディレクトリと区別する。
proc ::tk::dialog::file::Join {dir name} {
    if {[string match ~* $name] && [file exists [file join $dir ./$name]]} {return [file join $dir ./$name]}
    file join $dir $name
}

# 名前の一覧。隠しファイルは、設定されているときだけ含める。
proc ::tk::dialog::file::Glob {dir types patterns} {
    variable showHiddenVar
    set found [glob -nocomplain -tails -directory $dir -types $types -- {*}$patterns]
    if {$showHiddenVar} {
        lappend found {*}[glob -nocomplain -tails -directory $dir -types [concat $types hidden] -- {*}$patterns]
    }
    # globは「~」で始まる名前を「./~」で返す。
    foreach f $found {
        if {[string match ./~* $f]} {set f [string range $f 2 end]}
        if {$f ni {. ..}} {dict set names $f 1}
    }
    expr {[info exists names] ? [lsort -dictionary [dict keys $names]] : {}}
}

proc ::tk::dialog::file::Refresh {w {select ""}} {
    upvar #0 ::tk::dialog::file::State$w d
    set l $w.f.l
    $l delete 0 end
    set d(items) {}
    set d(shown) ""
    if {[file dirname $d(path)] ne $d(path)} {set d(items) ..}
    set dirs [Glob $d(path) d *]
    lappend d(items) {*}$dirs
    set d(nDirs) [llength $d(items)]
    foreach name $d(items) {$l insert end $name/}
    if {$d(type) ne "dir"} {
        foreach name $dirs {set isDir($name) 1}
        foreach name [Glob $d(path) {f l b c p s} $d(filter)] {
            if {[info exists isDir($name)]} continue
            lappend d(items) $name
            $l insert end $name
        }
    }
    set i [expr {max(0, [lsearch -exact $d(items) $select])}]
    $l activate $i
    $l see $i
}

proc ::tk::dialog::file::Show {w dir} {
    upvar #0 ::tk::dialog::file::State$w d
    set from [file tail $d(path)]
    set up [expr {$d(path) ne "" && [file dirname $d(path)] eq [file normalize $dir]}]
    set d(path) [file normalize $dir]
    set above [list $d(path)]
    for {set p $d(path)} {[file dirname $p] ne $p} {lappend above $p} {set p [file dirname $p]}
    foreach v [file volumes] {if {$v ni $above} {lappend above $v}}
    $w.dir configure -values $above
    $w.dir current 0
    if {$d(type) eq "dir"} {
        $w.ent delete 0 end
        $w.ent insert 0 $d(path)
        $w.ent icursor end
    }
    Refresh $w [expr {$up ? $from : ""}]
}

proc ::tk::dialog::file::Go {w dir} {
    upvar #0 ::tk::dialog::file::State$w d
    if {![Readable $dir]} {
        Warn $w "Cannot change to the directory \"$dir\".\nPermission denied."
        if {[winfo exists $w]} {$w.dir current 0}
        return
    }
    if {$d(type) eq "open"} {$w.ent delete 0 end}
    Show $w $dir
}

proc ::tk::dialog::file::Up w {
    upvar #0 ::tk::dialog::file::State$w d
    Go $w [file dirname $d(path)]
}

proc ::tk::dialog::file::SetType w {
    upvar #0 ::tk::dialog::file::State$w d
    set d(typeName) [lindex [dict keys $d(types)] [$w.type current]]
    set d(filter) [dict get $d(types) $d(typeName)]
    if {![llength $d(filter)]} {set d(filter) *}
    if {$d(path) ne ""} {Refresh $w}
}

# 拡張子を省いたときに補うもの。指定が無ければ、選んでいる種類の最初のもの。
proc ::tk::dialog::file::Extension w {
    upvar #0 ::tk::dialog::file::State$w d
    set ext $d(-defaultextension)
    if {$ext eq "" && [info exists d(typeName)]} {
        set ext [string trimleft [lsearch -inline -regexp $d(filter) {^\*\.\w+$}] *]
    }
    if {$ext ne "" && ![string match .* $ext]} {set ext .$ext}
    return $ext
}

# 一覧で選んだものを入力欄に写す。
proc ::tk::dialog::file::Browse w {
    upvar #0 ::tk::dialog::file::State$w d
    set names {}
    foreach i [$w.f.l curselection] {
        if {$d(type) eq "dir"} {
            lappend names [file normalize [Join $d(path) [lindex $d(items) $i]]]
        } elseif {$i >= $d(nDirs)} {
            lappend names [lindex $d(items) $i]
        }
    }
    # 保存先を探している間は、入力した名前を消さない。
    if {![llength $names] && $d(type) ne "open"} return
    set d(chosen) $names
    set d(shown) [expr {[llength $names] == 1 ? [lindex $names 0] : $names}]
    $w.ent delete 0 end
    $w.ent insert 0 $d(shown)
    $w.ent icursor end
}

# 一覧で決定した。ディレクトリなら中へ移る。
proc ::tk::dialog::file::Invoke w {
    upvar #0 ::tk::dialog::file::State$w d
    set i [$w.f.l index active]
    if {$i < 0 || $i >= [llength $d(items)]} return
    if {$i < $d(nDirs)} {
        Go $w [Join $d(path) [lindex $d(items) $i]]
        return
    }
    if {$i ni [$w.f.l curselection]} {
        $w.f.l selection clear 0 end
        $w.f.l selection set $i
    }
    Browse $w
    Accept $w
}

proc ::tk::dialog::file::Ok w {
    upvar #0 ::tk::dialog::file::State$w d
    set sel [$w.f.l curselection]
    if {$d(type) ne "dir" && [llength $sel] == 1 && [lindex $sel 0] < $d(nDirs)} {
        Go $w [Join $d(path) [lindex $d(items) [lindex $sel 0]]]
    } else {
        Accept $w
    }
}

# 入力欄の内容で決定する。
proc ::tk::dialog::file::Accept w {
    upvar #0 ::tk::dialog::file::State$w d
    set text [$w.ent get]
    if {$text eq ""} return
    set names [list $text]
    if {$d(type) eq "open" && $d(-multiple)} {
        if {$text eq $d(shown)} {
            set names $d(chosen)
        } elseif {[string is list $text] && ![file exists [Join $d(path) $text]]} {
            set names $text
        }
    }
    set result {}
    foreach name $names {
        if {[catch {file normalize [Join $d(path) $name]} p]} {
            Warn $w "Invalid file name \"$name\"."
            return
        }
        set parent [file dirname $p]
        if {$d(type) eq "dir"} {
            if {![file isdirectory $p] && ($d(-mustexist) || [file exists $p])} {
                Warn $w "Directory \"$p\" does not exist."
                return
            }
            lappend result $p
            continue
        }
        if {[file isdirectory $p]} {
            $w.ent delete 0 end
            Go $w $p
            return
        }
        if {![file isdirectory $parent]} {
            Warn $w "Directory \"$parent\" does not exist."
            return
        }
        if {[regexp {[*?]} $name] && ![file exists $p]} {
            set d(filter) [list [file tail $p]]
            $w.ent delete 0 end
            Go $w $parent
            return
        }
        if {[file extension $p] eq "" && !($d(type) eq "open" && [file exists $p])} {append p [Extension $w]}
        if {$d(type) eq "open" && ![file exists $p]} {
            Warn $w "File \"$p\" does not exist."
            return
        }
        lappend result $p
    }
    if {$d(type) eq "save" && $d(-confirmoverwrite) && [file exists [lindex $result 0]]} {
        if {[tk_messageBox -icon warning -type yesno -default no -parent $w -title $d(-title) -message \
                "File \"[lindex $result 0]\" already exists.\nDo you want to overwrite it?"] ne "yes"} return
    }
    if {![winfo exists $w]} return
    if {$d(type) ne "dir"} {set d(path) [file dirname [lindex $result 0]]}
    Finish $w [expr {$d(type) eq "open" && $d(-multiple) ? $result : [lindex $result 0]}]
}

proc ::tk::dialog::file::ToList w {
    focus $w.f.l
    $w.f.l selection set active
    Browse $w
}

# 一覧で文字を打つと、その文字で始まる項目へ移る。間を置かずに打てば、続きの文字とみなす。
proc ::tk::dialog::file::TypeAhead {w char} {
    upvar #0 ::tk::dialog::file::State$w d
    if {$char eq "" || ![string is print -strict $char] || $char eq " "} return
    set now [clock milliseconds]
    set d(typed) [expr {$now - $d(typedAt) < 1000 ? "$d(typed)$char" : $char}]
    set d(typedAt) $now
    set n [string length $d(typed)]
    set i 0
    foreach name $d(items) {
        if {[string equal -nocase -length $n $d(typed) $name]} {
            ::tk::ListboxSelectOnly $w.f.l $i
            $w.f.l selection anchor $i
            $w.f.l activate $i
            $w.f.l see $i
            return
        }
        incr i
    }
}

# 入力欄のTab。名前の続きを補う。偽を返したとき(補うものが無いとき)は、通常の移動になる。
proc ::tk::dialog::file::Complete w {
    upvar #0 ::tk::dialog::file::State$w d
    set text [$w.ent get]
    set tail [expr {[string match */ $text] ? "" : [file tail $text]}]
    if {$tail eq "" || [$w.ent index insert] != [$w.ent index end] || [$w.ent selection present]} {return 0}
    set head [string range $text 0 end-[string length $tail]]
    if {[catch {file normalize [Join $d(path) $head]} dir] || ![Readable $dir]} {return 0}
    set pattern [string map {\\ \\\\ * \\* ? \\? [ \\[ ] \\] \{ \\\{ \} \\\}} $tail]*
    set dirs [Glob $dir d [list $pattern]]
    set found $dirs
    if {$d(type) ne "dir"} {lappend found {*}[Glob $dir {f l} [list $pattern]]}
    set found [lsort -unique $found]
    if {![llength $found]} {return 0}
    set common [lindex $found 0]
    foreach f $found {
        while {![string equal -length [string length $common] $common $f]} {set common [string range $common 0 end-1]}
    }
    if {[llength $found] == 1 && $found in $dirs} {append common /}
    # 候補が絞れないときは、続きを入力できるように留まる。
    if {$common eq $tail} {return [expr {$tail ni $found}]}
    if {$common eq ""} {return 0}
    $w.ent delete 0 end
    $w.ent insert 0 $head$common
    $w.ent icursor end
    return 1
}

# イベント処理中のエラー。標準エラー出力では画面が崩れるため、ダイアログで見せる。
proc bgerror msg {
    variable ::tk::Priv
    set info $::errorInfo
    if {[info exists Priv(inError)] || ![winfo exists .]
            || [info exists ::env(TUITK_BACKEND)] && $::env(TUITK_BACKEND) eq "headless"} {
        puts stderr $info
        return
    }
    set Priv(inError) 1
    catch {tk_messageBox -icon error -title "Application Error" -message $msg -detail $info}
    unset -nocomplain Priv(inError)
}

# ------------------------------------------------------------ 色の選択

namespace eval ::tk::dialog::color {
    variable last ""              ;# 最後に選んだ色
}

# 色の指定を{赤 緑 青}(各0から255)に直す。色として読めなければエラー。
proc ::tk::dialog::color::Parse color {
    if {$color eq ""} {return -code error "unknown color name \"\""}
    lmap v [winfo rgb . $color] {expr {$v >> 8}}
}

proc ::tk::dialog::color::Hex rgb {format #%02x%02x%02x {*}$rgb}

# 色見本の一覧。上の段は灰色、その下は色相を12に分け、明るい順に並べる。
proc ::tk::dialog::color::Palette {} {
    set rows [list [lmap i {0 1 2 3 4 5 6 7 8 9 10 11} {set v [expr {round(255 - $i * 255 / 11.0)}]; Hex [list $v $v $v]}]]
    foreach light {0.85 0.7 0.5 0.35 0.2} {
        lappend rows [lmap i {0 1 2 3 4 5 6 7 8 9 10 11} {
            Hex [lmap shift {0 8 4} {
                # 色相の円の上での、赤・緑・青それぞれの強さ(0から1)
                set d [expr {abs(($i + $shift) % 12 - 6)}]
                set v [expr {min(1.0, max(0.0, ($d - 2) / 2.0))}]
                expr {round(255 * ($light + ($v - 0.5) * (1 - abs(2 * $light - 1))))}
            }]
        }]
    }
    return $rows
}

proc tk_chooseColor args {
    set last $::tk::dialog::color::last
    array set o [list -initialcolor [expr {$last eq "" ? [. cget -background] : $last}] -parent . -title Color]
    ::tk::ParseOptions o $args
    set rgb [::tk::dialog::color::Parse $o(-initialcolor)]
    if {![winfo exists $o(-parent)]} {return -code error "bad window path name \"$o(-parent)\""}

    set w [expr {$o(-parent) eq "." ? "" : $o(-parent)}].__tk__color
    destroy $w
    upvar #0 ::tk::dialog::color::State$w d
    unset -nocomplain d
    set d(palette) [::tk::dialog::color::Palette]
    toplevel $w -class TkColorDialog -padx 1u
    wm transient $w [winfo toplevel $o(-parent)]   ;# タスクバーに並べず、閉じるボタンだけにする
    wm resizable $w 0 0
    wm title $w $o(-title)
    wm protocol $w WM_DELETE_WINDOW [list ::tk::dialog::color::Cancel $w]
    bind $w <Escape> [list ::tk::dialog::color::Cancel $w]

    # 画面が低くてもボタンが隠れないよう、先に下端へ配置する。
    frame $w.b
    button $w.b.ok -text OK -width 6 -command [list ::tk::dialog::color::Ok $w]
    button $w.b.cancel -text Cancel -width 6 -command [list ::tk::dialog::color::Cancel $w]
    pack $w.b.ok $w.b.cancel -side left -padx 1u
    pack $w.b -side bottom

    frame $w.p -takefocus 1
    set y 0
    foreach row $d(palette) {
        set x 0
        foreach color $row {
            label $w.p.c$y-$x -width 2 -bd 0 -padx 0 -pady 0 -background $color \
                -foreground [expr {[::tk::dialog::color::Light [::tk::dialog::color::Parse $color]] ? "#000000" : "#ffffff"}]
            bind $w.p.c$y-$x <Button-1> [list ::tk::dialog::color::Pick $w $x $y]
            bind $w.p.c$y-$x <Double-Button-1> [list ::tk::dialog::color::Ok $w]
            grid $w.p.c$y-$x -row $y -column $x
            incr x
        }
        incr y
    }
    foreach {key dx dy} {Left -1 0 Right 1 0 Up 0 -1 Down 0 1 Home -99 0 End 99 0 Prior 0 -99 Next 0 99} {
        bind $w.p <$key> [list ::tk::dialog::color::Move $w $dx $dy]
    }
    bind $w.p <space> "[list ::tk::dialog::color::Move $w 0 0]; break"
    bind $w.p <FocusIn> [list ::tk::dialog::color::Mark $w]
    bind $w.p <FocusOut> [list ::tk::dialog::color::Mark $w]
    pack $w.p -side top -pady {0 1u}

    frame $w.s
    set y 0
    foreach {k name} {r Red g Green b Blue} {
        label $w.s.l$k -text $name:
        scale $w.s.$k -orient horizontal -from 0 -to 255 -showvalue 0 -length 18u \
            -command [list ::tk::dialog::color::Scaled $w]
        label $w.s.v$k -width 4 -anchor e
        grid $w.s.l$k $w.s.$k $w.s.v$k -row $y -sticky w
        bind $w.s.$k <Return> [list ::tk::dialog::color::Ok $w]
        incr y
    }
    label $w.s.lsel -text Color:
    entry $w.s.e -width 18
    grid $w.s.lsel -row $y -column 0 -sticky w
    grid $w.s.e -row $y -column 1 -columnspan 2 -sticky ew
    label $w.s.lold -text "Old/New:"
    frame $w.s.c
    label $w.s.c.old -width 8 -bd 0 -background [::tk::dialog::color::Hex $rgb]
    label $w.s.c.new -width 8 -bd 0
    pack $w.s.c.old $w.s.c.new -side left
    bind $w.s.c.old <Button-1> [list ::tk::dialog::color::Set $w $rgb]
    grid $w.s.lold $w.s.c - -sticky w -pady {1u 0}
    grid columnconfigure $w.s 1 -weight 1
    pack $w.s -side top -pady {0 1u}

    bind $w.p <Return> [list ::tk::dialog::color::Ok $w]
    bind $w.s.e <Return> [list ::tk::dialog::color::Ok $w]
    $w.s.e configure -textvariable ::tk::dialog::color::State${w}(text)
    set d(cursor) {}
    set d(rgb) {}
    set d(text) ""
    ::tk::dialog::color::Set $w $rgb
    trace add variable d(text) write [list ::tk::dialog::color::Typed $w]

    set result [::tk::Modal $w $w.p ::tk::dialog::color::State${w}(result) {}]
    unset -nocomplain d
    # tk_getOpenFileと同じ理由で、新しい文字列を返す。
    if {$result eq ""} {return [string trim " "]}
    set ::tk::dialog::color::last $result
    return $result
}

proc ::tk::dialog::color::Cancel w {set ::tk::dialog::color::State${w}(result) {}}

# 上に重ねる文字を黒にした方が読みやすい、明るい色か。
proc ::tk::dialog::color::Light rgb {
    lassign $rgb r g b
    expr {299 * $r + 587 * $g + 114 * $b > 128000}
}

# 色を変え、すべての表示を合わせる。入力欄で書いている途中なら、入力欄は書き換えない。
proc ::tk::dialog::color::Set {w rgb {typing 0}} {
    upvar #0 ::tk::dialog::color::State$w d
    set color [Hex $rgb]
    if {!$typing && $d(text) ne $color} {
        set d(setting) 1
        set d(text) $color
        unset d(setting)
        $w.s.e icursor end
    }
    if {$d(rgb) eq $rgb} return
    set d(rgb) $rgb
    foreach k {r g b} v $rgb {
        $w.s.$k set $v
        $w.s.v$k configure -text $v
    }
    $w.s.c.new configure -background $color
    Mark $w
}

proc ::tk::dialog::color::Scaled {w args} {
    set rgb [lmap k {r g b} {expr {int([$w.s.$k get])}}]
    # 色を変えたときの通知は遅れて届く。そのときは既に同じ値なので、何も起きない。
    if {$rgb ne [set ::tk::dialog::color::State${w}(rgb)]} {Set $w $rgb}
}

proc ::tk::dialog::color::Typed {w args} {
    upvar #0 ::tk::dialog::color::State$w d
    if {[info exists d(setting)] || [catch {Parse [string trim $d(text)]} rgb]} return
    Set $w $rgb 1
}

# 一覧の中の、今の色に最も近い見本に印を付ける。同じ色が無ければ、キーで操作している間だけ付ける。
proc ::tk::dialog::color::Mark w {
    upvar #0 ::tk::dialog::color::State$w d
    if {![winfo exists $w.p]} return
    if {[llength $d(cursor)]} {$w.p.c[join $d(cursor) -] configure -text ""}
    if {![llength $d(cursor)] || [lindex $d(palette) {*}$d(cursor)] ne [Hex $d(rgb)]} {
        lassign $d(rgb) r g b
        set best Inf
        set y 0
        foreach row $d(palette) {
            set x 0
            foreach color $row {
                lassign [Parse $color] cr cg cb
                set dist [expr {($r - $cr) ** 2 + ($g - $cg) ** 2 + ($b - $cb) ** 2}]
                if {$dist < $best} {
                    set best $dist
                    set d(cursor) [list $y $x]
                }
                incr x
            }
            incr y
        }
    }
    set focused [expr {[focus] eq "$w.p"}]
    if {$focused || [lindex $d(palette) {*}$d(cursor)] eq [Hex $d(rgb)]} {
        $w.p.c[join $d(cursor) -] configure -text [expr {$focused ? {[]} : "()"}]
    }
}

proc ::tk::dialog::color::Pick {w x y} {
    upvar #0 ::tk::dialog::color::State$w d
    focus $w.p
    Set $w [Parse [lindex $d(palette) $y $x]]
}

proc ::tk::dialog::color::Move {w dx dy} {
    upvar #0 ::tk::dialog::color::State$w d
    lassign $d(cursor) y x
    Pick $w [expr {max(0, min(11, $x + $dx))}] [expr {max(0, min([llength $d(palette)] - 1, $y + $dy))}]
}

proc ::tk::dialog::color::Ok w {
    upvar #0 ::tk::dialog::color::State$w d
    Scaled $w      ;# scaleを動かした直後だと、まだ通知が届いていない
    if {[catch {Parse [string trim $d(text)]} rgb]} {
        tk_messageBox -icon warning -parent $w -message $rgb
        if {[winfo exists $w.s.e]} {
            focus $w.s.e
            $w.s.e selection range 0 end
            $w.s.e icursor end
        }
        return
    }
    set d(result) [Hex $rgb]
}

# ------------------------------------------------------------ コンソール
#
# Tkのconsoleコマンド(WindowsとmacOSのwishにあるもの)。画面の中に対話用の窓を出す。
# 評価する部分は ::tuitk::console::evaluator で差し替えられる(Pythonからは、Pythonで評価するものを渡す)。
# evaluatorは、入力をもらい {ok|error 出力 続きが要るか} を返すコマンドの接頭辞。

namespace eval ::tuitk::console {
    variable w .tuitk_console
    variable evaluator ::tuitk::console::TclEval
    variable prompt {% }
    variable prompt2 {> }
    variable title ""
    variable history {}
    variable at 0              ;# 履歴の中の位置。末尾(=llength)は今の入力
    variable pending ""        ;# 続きを待っている入力
    variable busy 0
    variable onClose hide      ;# 閉じるボタンで隠す。引数なしで起動したときはexit
    variable language tcl      ;# evaluatorの言語(tuitk::attachでつないだ側に知らせる)
    variable remote 0          ;# 別の端末からつないだ側の入力を評価している間は1(exitで切る)
    variable detach ""         ;# 評価の中でexit、quit、detachを呼んだら、その終了コード
}

proc ::console {sub args} {
    set w $::tuitk::console::w
    switch -- $sub {
        show {
            ::tuitk::console::Create
            wm deiconify $w
            raise $w
            focus $w.t
        }
        hide {
            if {[winfo exists $w]} {wm withdraw $w}
        }
        title {
            if {[llength $args] > 1} {return -code error {wrong # args: should be "console title ?title?"}}
            if {[llength $args]} {
                set ::tuitk::console::title [lindex $args 0]
                if {[winfo exists $w]} {wm title $w [lindex $args 0]}
                return
            }
            return [::tuitk::console::Title]
        }
        eval {
            if {[llength $args] != 1} {return -code error {wrong # args: should be "console eval script"}}
            return [namespace eval ::tuitk::console [lindex $args 0]]
        }
        default {
            return -code error "bad option \"$sub\": must be eval, hide, show, or title"
        }
    }
}

proc ::tuitk::console::Title {} {
    variable title
    expr {$title ne "" ? $title : "[tk appname] Console"}
}

proc ::tuitk::console::Toggle {} {
    variable w
    if {[winfo exists $w] && [winfo ismapped $w] && [focus] ne "" && [winfo toplevel [focus]] eq $w} {
        console hide
    } else {
        console show
    }
}

proc ::tuitk::console::Create {} {
    variable w
    if {[winfo exists $w]} return
    set sw [winfo screenwidth .]
    set sh [winfo screenheight .]
    set cw [expr {max(30, $sw * 4 / 5)}]
    set ch [expr {max(6, $sh * 2 / 5)}]
    toplevel $w
    wm title $w [Title]
    wm geometry $w ${cw}x${ch}+[expr {($sw - $cw) / 2}]+[expr {max(0, $sh - $ch - 2)}]
    wm protocol $w WM_DELETE_WINDOW ::tuitk::console::Close
    text $w.t -wrap char -yscrollcommand [list $w.s set] -undo 0
    scrollbar $w.s -command [list $w.t yview]
    pack $w.s -side right -fill y
    pack $w.t -side left -fill both -expand 1
    $w.t tag configure error -foreground red
    $w.t tag configure prompt -foreground cyan
    bindtags $w.t [list $w.t TuitkConsole Text $w all]
    Prompt
}

proc ::tuitk::console::Close {} {
    variable onClose
    if {$onClose eq "exit"} {exit} else {console hide}
}

proc ::tuitk::console::Prompt {} {
    variable w
    variable prompt
    variable prompt2
    variable pending
    $w.t insert end [expr {$pending eq "" ? $prompt : $prompt2}] prompt
    $w.t mark set limit "end - 1 char"
    $w.t mark gravity limit left
    $w.t mark set insert end
    $w.t see end
}

proc ::tuitk::console::Output {text {tag {}}} {
    variable w
    if {$text eq ""} return
    if {[string index $text end] ne "\n"} {append text "\n"}
    $w.t insert end $text $tag
}

proc ::tuitk::console::Enter {} {
    variable w
    variable busy
    variable evaluator
    variable pending
    variable history
    variable at
    if {$busy} {bell; return}   ;# 評価の中の入れ子のイベントループからは受け付けない
    set line [$w.t get limit "end - 1 char"]
    $w.t mark set insert end
    $w.t insert end "\n"
    if {[string trim $line] ne "" && [lindex $history end] ne $line} {lappend history $line}
    set at [llength $history]
    set source [expr {$pending eq "" ? $line : "$pending\n$line"}]
    set busy 1
    try {
        lassign [{*}$evaluator $source] status text more
    } on error msg {
        lassign [list error $msg 0] status text more
    } finally {
        set busy 0
    }
    if {![winfo exists $w]} return
    if {$more} {
        set pending $source
    } else {
        set pending ""
        Output $text [expr {$status eq "error" ? "error" : ""}]
    }
    Prompt
}

proc ::tuitk::console::History {step} {
    variable w
    variable history
    variable at
    set n [expr {$at + $step}]
    if {$n < 0 || $n > [llength $history]} {bell; return}
    set at $n
    $w.t delete limit end
    $w.t insert end [lindex $history $at]
    $w.t mark set insert end
}

# Tclで評価する。評価の間、stdoutとstderrへのputsはコンソールに出す。
proc ::tuitk::console::TclEval {source} {
    if {![info complete $source]} {return {ok {} 1}}
    variable out ""
    # 端末は画面の操作に使っているので、標準入力を読むと止まってしまう。代わりにエラーにする。
    variable remote
    variable detach ""
    foreach cmd {puts gets read} {
        rename ::$cmd ::tuitk::console::Real[string totitle $cmd]
        proc ::$cmd args "::tuitk::console::[string totitle $cmd] {*}\$args"
    }
    # つないだ側からは、exit、quit、detachで切る。つないだ先のプログラムは動き続ける
    set saved {}
    if {$remote} {
        foreach cmd {exit quit detach} {
            if {[llength [info commands ::$cmd]]} {
                rename ::$cmd ::tuitk::console::Saved[string totitle $cmd]
                lappend saved $cmd
            }
            proc ::$cmd {{code 0}} {::tuitk::console::Detach $code}
        }
    }
    try {
        set code [catch {uplevel #0 $source} result]
    } finally {
        foreach cmd {puts gets read} {
            rename ::$cmd {}
            rename ::tuitk::console::Real[string totitle $cmd] ::$cmd
        }
        if {$remote} {
            foreach cmd {exit quit detach} {
                rename ::$cmd {}
                if {$cmd in $saved} {rename ::tuitk::console::Saved[string totitle $cmd] ::$cmd}
            }
        }
    }
    if {$detach ne ""} {
        # 評価の途中で切った。catchで捕まえられていても切る
        return [list detach $out $detach]
    }
    if {$result ne ""} {append out $result}
    list [expr {$code == 1 ? "error" : "ok"}] $out 0
}

proc ::tuitk::console::Detach {code} {
    variable detach
    if {![string is integer -strict $code]} {
        return -code error "expected integer but got \"$code\""
    }
    set detach $code
    return -code error -errorcode {TUITK DETACH} "detached"
}

proc ::tuitk::console::Gets args {
    if {[lindex $args 0] eq "stdin"} {
        return -code error "standard input is not available in the console (the terminal is used by the screen)"
    }
    ::tuitk::console::RealGets {*}$args
}

proc ::tuitk::console::Read args {
    if {"stdin" in [lrange $args 0 1]} {
        return -code error "standard input is not available in the console (the terminal is used by the screen)"
    }
    ::tuitk::console::RealRead {*}$args
}

proc ::tuitk::console::Puts args {
    variable out
    set nonl [expr {[lindex $args 0] eq "-nonewline"}]
    set rest [lrange $args $nonl end]
    if {[llength $rest] == 1 || ([llength $rest] == 2 && [lindex $rest 0] in {stdout stderr})} {
        append out [lindex $rest end] [expr {$nonl ? "" : "\n"}]
        return
    }
    ::tuitk::console::RealPuts {*}$args
}

bind TuitkConsole <Return> {::tuitk::console::Enter; break}
bind TuitkConsole <KP_Enter> {::tuitk::console::Enter; break}
bind TuitkConsole <Up> {::tuitk::console::History -1; break}
bind TuitkConsole <Down> {::tuitk::console::History 1; break}
# 前の出力とプロンプトは変えさせない
bind TuitkConsole <KeyPress> {
    if {[string length %A] && [%W compare insert < limit]} {%W mark set insert end}
}
bind TuitkConsole <BackSpace> {
    if {[%W tag ranges sel] eq "" && [%W compare insert <= limit]} break
    if {[%W tag ranges sel] ne "" && [%W compare sel.first < limit]} break
}
bind TuitkConsole <Delete> {
    if {[%W compare insert < limit]} break
}
bind TuitkConsole <<Paste>> {
    if {[%W compare insert < limit]} {%W mark set insert end}
}
bind TuitkConsole <<Cut>> {
    if {[%W tag ranges sel] ne "" && [%W compare sel.first < limit]} break
}

# F12でコンソールを開け閉めする(tuish --console、python -m tuitkinter --console)
proc ::tuitk::console::BindKey {} {
    bind all <F12> {::tuitk::console::Toggle; break}
}

# スクリプトなしで起動したとき(wishの対話モードに相当)。コンソールを閉じると終わる。
proc ::tuitk::console::Interactive {} {
    variable onClose exit
    BindKey
    console show
}

# ------------------------------------------------------------ 別の端末からの接続(tuitk::attach)

namespace eval ::tuitk::attach {
    variable handle ""
}

# つないだ側から届いたソースを、コンソールと同じevaluatorで評価する。コンソールで評価している最中ならbusy
proc ::tuitk::attach::Evaluate {source} {
    if {$::tuitk::console::busy} {return busy}
    set ::tuitk::console::busy 1
    set ::tuitk::console::remote 1
    try {
        set r [{*}$::tuitk::console::evaluator $source]
    } on error msg {
        set r [list error $msg 0]
    } finally {
        set ::tuitk::console::busy 0
        set ::tuitk::console::remote 0
    }
    return $r
}

# 待ち受けを始め、名前を返す。nameが空かonなら「アプリの名前-pid」。authとpasswordは空なら指定しない
proc ::tuitk::attach::Start {name auth password} {
    if {$name in {"" on 1}} {
        regsub -all {[^A-Za-z0-9._-]} [tk appname] _ base
        set name [string range [string trimleft $base .] 0 29]-[pid]
    }
    set opts {}
    if {$auth ne ""} {lappend opts -auth $auth}
    if {$password ne ""} {lappend opts -password $password}
    tuitk::attach listen $name {*}$opts
    return $name
}

# パスワードを環境変数から読む(TUITK_ATTACH_PASSWORD、TUITK_ATTACH_PASSWORD_FILE)。無ければ空
proc ::tuitk::attach::EnvPassword {} {
    if {[info exists ::env(TUITK_ATTACH_PASSWORD)] && $::env(TUITK_ATTACH_PASSWORD) ne ""} {
        return $::env(TUITK_ATTACH_PASSWORD)
    }
    if {[info exists ::env(TUITK_ATTACH_PASSWORD_FILE)] && $::env(TUITK_ATTACH_PASSWORD_FILE) ne ""} {
        set f [open $::env(TUITK_ATTACH_PASSWORD_FILE)]
        fconfigure $f -encoding utf-8
        set pw [string trimright [gets $f] \r]
        close $f
        return $pw
    }
    return ""
}

# tuish --allow-attach と TUITK_ATTACH から始める
proc ::tuitk::attach::FromEnv {name} {
    set auth [expr {[info exists ::env(TUITK_ATTACH_AUTH)] ? $::env(TUITK_ATTACH_AUTH) : ""}]
    Start $name $auth [EnvPassword]
}

# つなぐ側。端末なら画面にコンソールを出して動かし続け、-1を返す。そうでなければ、標準入力のコマンドを
# 順に送って結果を書き、終了コード(エラーがあれば1)を返す。
proc ::tuitk::attach::Client {name} {
    variable handle
    if {$name eq ""} {
        set names [tuitk::attach list]
        if {[llength $names] == 0} {
            return -code error "no program of yours accepts attach (start one with --allow-attach)"
        }
        if {[llength $names] > 1} {
            return -code error "several programs accept attach; give one of the names:\n  [join $names "\n  "]"
        }
        set name [lindex $names 0]
    }
    lassign [tuitk::attach connect $name] handle lang auth app
    if {$auth eq "password"} {
        set pw [EnvPassword]
        if {$pw eq ""} {set pw [tuitk::attach secret "Password for $name: "]}
        tuitk::attach login $handle $pw
    }
    if {![tuitk::attach terminal]} {
        return [Batch $lang]
    }
    set ::tuitk::console::evaluator [list ::tuitk::attach::Remote $handle]
    set ::tuitk::console::language $lang
    if {$lang eq "python"} {
        set ::tuitk::console::prompt {>>> }
        set ::tuitk::console::prompt2 {... }
    }
    console title "$name ($app, attached)"
    wm withdraw .
    set ::tuitk::console::onClose exit
    console show
    wm state $::tuitk::console::w zoomed
    return -1
}

proc ::tuitk::attach::Remote {handle source} {
    if {[catch {tuitk::attach send $handle $source} r]} {
        return [list error "$r (close this window to quit)" 0]
    }
    lassign $r st text code
    if {$st eq "detach"} {
        # exit、quit、detachで切った。つないだ先は動き続ける
        tuitk::attach disconnect $handle
        after idle [list exit $code]
        return [list ok $text 0]
    }
    return $r
}

proc ::tuitk::attach::Batch {lang} {
    variable handle
    set status 0
    set pending ""
    fconfigure stdin -encoding utf-8
    fconfigure stdout -encoding utf-8
    while {[gets stdin line] >= 0} {
        set source [expr {$pending eq "" ? $line : "$pending\n$line"}]
        lassign [tuitk::attach send $handle $source] st text more
        if {$st eq "detach"} {
            # 切った。3つ目は終了コード
            if {$text ne ""} {puts -nonewline $text}
            tuitk::attach disconnect $handle
            return $more
        }
        if {$more} {
            set pending $source
            continue
        }
        set pending ""
        if {$text ne ""} {
            if {[string index $text end] ne "\n"} {append text "\n"}
            puts -nonewline [expr {$st eq "error" ? "stderr" : "stdout"}] $text
        }
        if {$st eq "error"} {set status 1}
    }
    if {$pending ne ""} {
        # Pythonの複数行の文は、空の行で終わる
        lassign [tuitk::attach send $handle "$pending\n"] st text more
        if {$st eq "detach"} {
            # 切った。3つ目は終了コード
            if {$text ne ""} {puts -nonewline $text}
            tuitk::attach disconnect $handle
            return $more
        }
        if {$text ne ""} {puts -nonewline [expr {$st eq "error" ? "stderr" : "stdout"}] $text}
        if {$st eq "error" || $more} {set status 1}
    }
    tuitk::attach disconnect $handle
    return $status
}
