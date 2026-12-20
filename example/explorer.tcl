# フォルダの中身をツリーで表示し、選んだファイルを隣のタブで読む。
# 使い方: tuish example/explorer.tcl ?フォルダ?     本物のTkでも動く(wish)
package require Tk

wm title . "tktui explorer"
# 幅の単位は、tktuiでは文字、本物のTkではピクセル。
set unit [expr {[tk windowingsystem] eq "tui" ? 1 : 8}]

ttk::notebook .n
pack .n -fill both -expand 1

frame .n.files
.n add .n.files -text ファイル
ttk::treeview .n.files.t -columns {size time} -selectmode browse -yscrollcommand {.n.files.s set}
ttk::scrollbar .n.files.s -command {.n.files.t yview}
pack .n.files.s -side right -fill y
pack .n.files.t -fill both -expand 1

frame .n.view
.n add .n.view -text 内容
text .n.view.t -wrap none -state disabled -yscrollcommand {.n.view.s set}
ttk::scrollbar .n.view.s -command {.n.view.t yview}
pack .n.view.s -side right -fill y
pack .n.view.t -fill both -expand 1

label .status -anchor w -text "矢印: 移動と開閉  Enter: 開く  Ctrl+PageUp/PageDown: タブ  Ctrl+C: 終了"
pack .status -fill x

set tree .n.files.t
$tree heading #0 -text 名前 -anchor w
$tree heading size -text サイズ -anchor e
$tree heading time -text 更新日時 -anchor w
$tree column #0 -width [expr {30 * $unit}]
$tree column size -width [expr {12 * $unit}] -anchor e -stretch 0
$tree column time -width [expr {18 * $unit}] -stretch 0
$tree tag configure dir -foreground blue

# 項目のIDにはパスをそのまま使う。フォルダの中身は、開いたときに読む。
proc fill {dir parent} {
    global tree
    $tree delete [$tree children $parent]
    set dirs [lsort [glob -nocomplain -directory $dir -types d *]]
    set files [lsort [glob -nocomplain -directory $dir -types f *]]
    foreach f [concat $dirs $files] {
        if {[catch {file stat $f st}]} continue
        set time [clock format $st(mtime) -format "%Y-%m-%d %H:%M"]
        if {$st(type) eq "directory"} {
            $tree insert $parent end -id $f -text [file tail $f] -values [list {} $time] -tags dir
            $tree insert $f end    ;# 開けることを示すための仮の項目
        } else {
            $tree insert $parent end -id $f -text [file tail $f] -values [list $st(size) $time]
        }
    }
}

proc show file {
    set t .n.view.t
    $t configure -state normal
    $t delete 1.0 end
    if {[catch {
        set ch [open $file]
        fconfigure $ch -encoding utf-8
        set data [read $ch 200000]
        close $ch
        $t insert end $data
    } msg]} {$t insert end "読めませんでした: $msg"}
    $t configure -state disabled
    $t mark set insert 1.0
    $t see insert
    .n tab .n.view -text [file tail $file]
    .n select .n.view
    focus $t
}

bind $tree <<TreeviewOpen>> {fill [%W focus] [%W focus]}
bind $tree <Return> {
    set file [%W focus]
    if {[file isfile $file]} {show $file; break}
}

set top [file normalize [expr {[llength $argv] ? [lindex $argv 0] : "."}]]
fill $top {}
ttk::notebook::enableTraversal .n
focus $tree
set firstItem [lindex [$tree children {}] 0]
if {$firstItem ne ""} {$tree focus $firstItem; $tree selection set [list $firstItem]}
