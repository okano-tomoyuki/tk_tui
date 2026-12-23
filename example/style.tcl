# style.tcl -- a dark color scheme made with ttk::style. build/make/tuish example/style.tcl
wm title . style
set s ttk::style
$s theme use clam
$s configure . -background #1e2030 -foreground #c8d3f5
$s configure TButton -background #3b4261 -padding {1 0}
$s map TButton -background {active #7aa2f7 focus #ff9e64} -foreground {active black focus black}
$s configure Flat.TButton -relief flat -background #444a73
$s configure TEntry -fieldbackground #2f334d -selectbackground #7aa2f7
$s configure TCombobox -fieldbackground #2f334d
$s configure Treeview -fieldbackground #222436 -background #222436
$s configure Treeview.Heading -background #3b4261 -foreground #ffc777
$s map Treeview -background {selected #ffc777} -foreground {selected black}
$s layout Treeview {Treeview.treearea}
$s configure TNotebook.Tab -background #2f334d -padding {1 0}
$s map TNotebook.Tab -background {selected #7aa2f7} -foreground {selected black}
$s configure Horizontal.TProgressbar -background #c3e88d -troughcolor #2f334d
$s configure TScrollbar -background #7aa2f7 -troughcolor #2f334d
$s configure Title.TLabel -font {Arial 12 bold} -foreground #ffc777
ttk::frame .f -padding 1; pack .f -fill both -expand 1
ttk::label .f.t -text "Title label" -style Title.TLabel
ttk::button .f.b -text Button; ttk::button .f.c -text Flat -style Flat.TButton; ttk::checkbutton .f.k -text Check
ttk::entry .f.e; .f.e insert 0 "entry text"; .f.e selection range 0 5
ttk::combobox .f.cb -values {a b} -state readonly; .f.cb set combo
ttk::progressbar .f.p -value 40; ttk::scale .f.s -value .3
ttk::scrollbar .f.sb -orient horizontal; .f.sb set .2 .5
ttk::labelframe .f.lf -text Labelframe; ttk::label .f.lf.l -text inside; pack .f.lf.l
ttk::notebook .f.n; foreach i {1 2 3} {.f.n add [ttk::frame .f.n.$i] -text Tab$i}; pack [ttk::label .f.n.1.l -text page]
ttk::treeview .f.tv -columns {a b} -show headings -height 5
foreach c {a b} {.f.tv heading $c -text $c; .f.tv column $c -width 12}
foreach i {1 2 3} {.f.tv insert {} end -id $i -values "$i v$i"}; .f.tv selection set 2
grid .f.t .f.b .f.c -sticky ew -padx 1; grid .f.k .f.e .f.cb -sticky ew -padx 1; grid .f.p .f.s .f.sb -sticky ew -padx 1; grid .f.lf .f.n - -sticky ew -padx 1; grid .f.tv - -  -sticky ew
focus .f.b
.f.n select 0
