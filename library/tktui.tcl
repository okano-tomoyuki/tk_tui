# tktui.tcl -- クラスバインディングなど、Tkでもスクリプトで実装されている部分
#
# このファイルを編集したら tools/embed.sh を実行し、src/tktui_library.c を更新すること。

namespace eval ::tk {
    variable Priv
    array set Priv {}
}
namespace eval ::ttk::style {
    variable theme default
}

# ------------------------------------------------------------ フォーカス移動

event add <<NextWindow>> <Tab>
event add <<PrevWindow>> <Shift-Tab> <ISO_Left_Tab>
event add <<Cut>> <Control-x>
event add <<Paste>> <Control-v>
# 多くの端末はControl-slashをControl-underscoreと同じ文字で送る。
event add <<SelectAll>> <Control-slash> <Control-underscore>

bind all <<NextWindow>> {focus [tk_focusNext %W]}
bind all <<PrevWindow>> {focus [tk_focusPrev %W]}

# 端末には「閉じる」ボタンのある枠が無いため、どの画面からでも終了できるようにする。
bind all <Control-c> {tktui::close %W}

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
    set show [$w cget -show]
    if {$show ne ""} {set s [string repeat [string index $show 0] [string length $s]]}
    clipboard clear
    clipboard append $s
    return 1
}

foreach ::tk::c {Entry TEntry TCombobox} {
    bind $::tk::c <Key> {tk::EntryInsert %W %A}
    # 修飾付きのキーが文字として入力されるのを防ぐ。
    bind $::tk::c <Control-Key> {# nothing}
    bind $::tk::c <Alt-Key> {# nothing}
    bind $::tk::c <Escape> {# nothing}
    bind $::tk::c <Return> {# nothing}
    bind $::tk::c <Tab> {# nothing}
    bind $::tk::c <Left> {tk::EntryMove %W [expr {[%W index insert] - 1}]}
    bind $::tk::c <Right> {tk::EntryMove %W [expr {[%W index insert] + 1}]}
    bind $::tk::c <Control-Left> {tk::EntryMove %W [tk::EntryWord %W -1]}
    bind $::tk::c <Control-Right> {tk::EntryMove %W [tk::EntryWord %W 1]}
    bind $::tk::c <Home> {tk::EntryMove %W 0}
    bind $::tk::c <End> {tk::EntryMove %W end}
    bind $::tk::c <Control-a> {tk::EntryMove %W 0}
    bind $::tk::c <Control-e> {tk::EntryMove %W end}
    bind $::tk::c <Shift-Left> {tk::EntryExtend %W [expr {[%W index insert] - 1}]}
    bind $::tk::c <Shift-Right> {tk::EntryExtend %W [expr {[%W index insert] + 1}]}
    bind $::tk::c <Shift-Home> {tk::EntryExtend %W 0}
    bind $::tk::c <Shift-End> {tk::EntryExtend %W end}
    bind $::tk::c <BackSpace> {
        if {[%W selection present] || [%W index insert] > 0} {
            tk::EntryDelete %W [expr {[%W index insert] - 1}] insert
        }
    }
    bind $::tk::c <Delete> {tk::EntryDelete %W insert [expr {[%W index insert] + 1}]}
    bind $::tk::c <Control-k> {%W delete insert end}
    bind $::tk::c <Control-u> {%W delete 0 insert}
    bind $::tk::c <<SelectAll>> {%W selection range 0 end; %W icursor end}
    # 選択があるときだけコピーとして扱い、無ければallの「閉じる」に進む。
    bind $::tk::c <Control-c> {if {[tk::EntryCopy %W]} break}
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
unset ::tk::c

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
bind Listbox <Up> {tk::ListboxMove %W [expr {[%W index active] - 1}]}
bind Listbox <Down> {tk::ListboxMove %W [expr {[%W index active] + 1}]}
bind Listbox <Prior> {tk::ListboxMove %W [expr {[%W index active] - [tk::ListboxPage %W]}]}
bind Listbox <Next> {tk::ListboxMove %W [expr {[%W index active] + [tk::ListboxPage %W]}]}
bind Listbox <Home> {tk::ListboxMove %W 0}
bind Listbox <End> {tk::ListboxMove %W end}
bind Listbox <Shift-Up> {tk::ListboxExtend %W [expr {max(0, [%W index active] - 1)}]}
bind Listbox <Shift-Down> {tk::ListboxExtend %W [expr {min([%W size] - 1, [%W index active] + 1)}]}
bind Listbox <Left> {%W xview scroll -1 units}
bind Listbox <Right> {%W xview scroll 1 units}
bind Listbox <space> {tk::ListboxToggle %W}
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
    listbox $w.f.l -bd 0 -height $rows -width [expr {max(1, [winfo width $cb] - 3)}] \
        -yscrollcommand [list $w.f.sb set]
    $w.f.l insert end {*}$values
    ttk::scrollbar $w.f.sb -command [list $w.f.l yview]
    if {[llength $values] > $rows} {pack $w.f.sb -side right -fill y}
    pack $w.f.l -side left -fill both -expand 1
    pack $w.f -fill both -expand 1

    # 下に入り切らず、上の方が広ければ上に開く。
    set y [expr {[winfo rooty $cb] + [winfo height $cb]}]
    set below [expr {[winfo screenheight $cb] - $y}]
    set height [expr {$rows + 2}]
    if {$height > $below && [winfo rooty $cb] > $below} {
        set height [expr {min($height, [winfo rooty $cb])}]
        set y [expr {[winfo rooty $cb] - $height}]
    } else {
        set height [expr {max(3, min($height, $below))}]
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
    grab set $w
    focus $w.f.l
    $w.f.l see $current
}

proc ::ttk::combobox::Unpost cb {
    destroy $cb.popdown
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

# 端末のクリップボードには触れられないため、アプリケーション内で完結させる。
proc clipboard {sub args} {
    variable ::tk::Priv
    if {[lindex $args 0] eq "-displayof"} {set args [lrange $args 2 end]}
    switch -- $sub {
        clear {unset -nocomplain Priv(clipboard); return}
        append {
            while {[string match -* [lindex $args 0]] && [llength $args] > 1} {
                set opt [lindex $args 0]
                set args [lrange $args [expr {$opt eq "--" ? 1 : 2}] end]
            }
            append Priv(clipboard) [lindex $args 0]
            return
        }
        get {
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

# ------------------------------------------------- 受け付けるが効果のない設定

# オプションデータベースとttkスタイルは未対応。多くのスクリプトが冒頭で呼ぶため、
# エラーにはせず読み飛ばす。
proc option {sub args} {
    if {$sub ni {add clear get readfile}} {
        return -code error "bad option \"$sub\": must be add, clear, get, or readfile"
    }
    return
}

proc ::ttk::style {sub args} {
    switch -- $sub {
        configure - map - layout - element - lookup {return}
        theme {
            switch -- [lindex $args 0] {
                names {return default}
                use {if {[llength $args] == 1} {return default}}
            }
            return
        }
        default {return -code error "bad command \"$sub\""}
    }
}

# ------------------------------------------------------------ ダイアログ

proc tk_messageBox args {
    variable ::tk::Priv
    array set o {
        -default "" -detail "" -icon info -message "" -parent . -title "" -type ok -command ""
    }
    foreach {k v} $args {
        if {![info exists o($k)]} {
            return -code error "bad option \"$k\": must be [join [lsort [array names o]] {, }]"
        }
        set o($k) $v
    }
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
    toplevel $w -class Dialog -padx 1
    wm title $w [expr {$o(-title) eq "" ? [string totitle $o(-icon)] : $o(-title)}]
    wm protocol $w WM_DELETE_WINDOW [list set ::tk::Priv(dialog) $cancel]
    # 本文が画面に収まらなくてもボタンが隠れないよう、先に下端へ配置する。
    frame $w.b
    pack $w.b -side bottom -pady 1
    set wrap [expr {max(20, min(60, [winfo screenwidth .] - 8))}]
    label $w.msg -text $o(-message) -wraplength $wrap -justify left -font bold
    pack $w.msg -side top -anchor w -padx 1 -pady {1 0}
    if {$o(-detail) ne ""} {
        label $w.detail -text $o(-detail) -wraplength $wrap -justify left
        pack $w.detail -side top -anchor w -padx 1 -pady {1 0}
    }
    foreach n $names {
        button $w.b.$n -text [string totitle $n] -width 6 \
            -command [list set ::tk::Priv(dialog) $n]
        pack $w.b.$n -side left -padx 1
        bind $w.b.$n <Left> {focus [tk_focusPrev %W]}
        bind $w.b.$n <Right> {focus [tk_focusNext %W]}
    }
    bind $w <Escape> [list set ::tk::Priv(dialog) $cancel]

    set oldFocus [focus]
    set oldGrab [grab current]
    set Priv(dialog) ""
    grab set $w
    focus $w.b.$o(-default)
    tkwait variable ::tk::Priv(dialog)
    if {![winfo exists .]} {return $cancel}
    set result $Priv(dialog)
    destroy $w
    if {$oldGrab ne "" && [winfo exists $oldGrab]} {catch {grab set $oldGrab}}
    if {$oldFocus ne "" && [winfo exists $oldFocus]} {focus $oldFocus}
    if {$o(-command) ne ""} {uplevel #0 $o(-command) [list $result]}
    return $result
}

# イベント処理中のエラー。標準エラー出力では画面が崩れるため、ダイアログで見せる。
proc bgerror msg {
    variable ::tk::Priv
    set info $::errorInfo
    if {[info exists Priv(inError)] || ![winfo exists .]
            || [info exists ::env(TKTUI_BACKEND)] && $::env(TKTUI_BACKEND) eq "headless"} {
        puts stderr $info
        return
    }
    set Priv(inError) 1
    catch {tk_messageBox -icon error -title "Application Error" -message $msg -detail $info}
    unset -nocomplain Priv(inError)
}
