# F12 opens a console in a running script (tuish --console). Run from the repository root: vhs docs/tapes/console.tape
Output docs/images/console.gif
Set Shell bash
Set FontFamily "DejaVu Sans Mono"
Set FontSize 14
Set Width 960
Set Height 640
Set Padding 16
Set Framerate 20
Set TypingSpeed 50ms

Hide
Type "export PATH=$PWD/build/make:$PATH COLORTERM=truecolor && clear"
Enter
Show

Type "tuish --console example/widgets.tcl"
Sleep 300ms
Enter
Sleep 1500ms
Escape@1ms
Type@1ms "[24~"
Sleep 1s
Type ".title configure -text {Changed while it runs} -bg darkgreen"
Enter
Sleep 1s
Type "set volume 80"
Enter
Sleep 1s
Type ".body.list.l insert 0 Kyoto"
Enter
Sleep 1500ms
Escape@1ms
Type@1ms "[24~"
Sleep 2s
Ctrl+C
Sleep 500ms
