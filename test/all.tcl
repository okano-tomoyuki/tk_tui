# 自動テストの入口。  使い方: tuish test/all.tcl ?ファイル名のパターン ...?
#
# headlessバックエンドで動かすため、端末は不要。画面の内容はtuitk::screen、
# 入力はtuitk::injectで確認・注入する。

package require tcltest 2.3
namespace import ::tcltest::*

if {![info exists env(TUITK_BACKEND)] || $env(TUITK_BACKEND) ne "headless"} {
    puts stderr "set TUITK_BACKEND=headless to run the tests"
    exit 2
}
set testDir [file dirname [file normalize [info script]]]
::tcltest::configure -testdir $testDir -verbose {body error}

# 既存のテストは、"."が画面全体を占める前提で書いてある(以前の動き)。
# 窓の状態とタスクバーを確かめるテストは、wm.testで個別に切り替える。
wm attributes . -fullscreen 1
tuitk::taskbar off

# ---- 各テストで使う補助 ----

proc cleanupWindows {} {
    destroy {*}[winfo children .]
    grid propagate . 1
    foreach seq [bind .] {bind . $seq {}}
    lassign [grid size .] cols rows
    for {set i 0} {$i < $cols} {incr i} {grid columnconfigure . $i -weight 0 -minsize 0 -pad 0 -uniform {}}
    for {set i 0} {$i < $rows} {incr i} {grid rowconfigure . $i -weight 0 -minsize 0 -pad 0 -uniform {}}
    focus .
    update
}
proc row {y} {string trimright [lindex [tuitk::screen] $y]}
# 1文字はそのまま、それ以外は「keysym ?修飾?」のリストとして扱う。
proc key {args} {
    foreach k $args {
        if {[string length $k] == 1} {tuitk::inject key $k} else {tuitk::inject key {*}$k}
    }
    update
}
proc click {x y {button 1}} {
    tuitk::inject press $button $x $y
    tuitk::inject release $button $x $y
    update
}
proc clickOn {w} {
    update
    click [expr {[winfo rootx $w] + [winfo width $w] / 2}] \
          [expr {[winfo rooty $w] + [winfo height $w] / 2}]
}
proc attrs {x y} {dict get [tuitk::cell $x $y] attrs}

# バックグラウンドエラーは失敗として扱えるよう記録する。
set bgErrors {}
proc bgerror msg {lappend ::bgErrors $msg}

set patterns [expr {[llength $argv] ? $argv : {*.test}}]
foreach pattern $patterns {
    foreach f [lsort [glob -directory $testDir $pattern]] {source -encoding utf-8 $f}
}
set failed $::tcltest::numTests(Failed)
puts "Total $::tcltest::numTests(Total) Passed $::tcltest::numTests(Passed)\
      Skipped $::tcltest::numTests(Skipped) Failed $failed"
if {[llength $bgErrors]} {puts "unexpected background errors: $bgErrors"; incr failed}
exit [expr {$failed > 0}]
