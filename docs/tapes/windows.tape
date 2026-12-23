# Moving between windows, maximizing and the taskbar (example/windows.tcl). Run from the repository root: vhs docs/tapes/windows.tape
Output docs/images/windows.gif
Set Shell bash
Set FontFamily "DejaVu Sans Mono"
Set Padding 16
Set Framerate 20
Set TypingSpeed 50ms
Set FontSize 14
Set Width 960
Set Height 560

Hide
Type "export PATH=$PWD/build/make:$PATH && clear"
Enter
Show

Type "tuish example/windows.tcl"
Sleep 300ms
Enter
Sleep 2s
Enter
Sleep 1s
Enter
Sleep 1s
Tab
Sleep 300ms
Tab
Sleep 300ms
Tab
Sleep 300ms
Enter
Sleep 1500ms
Enter
Sleep 1s
Ctrl+q
Sleep 1s
