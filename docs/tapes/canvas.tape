# canvas drawn with Braille and box-drawing characters (example/canvas.tcl). Run from the repository root: vhs docs/tapes/canvas.tape
Output docs/images/canvas.gif
Set Shell bash
Set FontFamily "DejaVu Sans Mono"
Set Padding 16
Set Framerate 20
Set TypingSpeed 50ms
Set FontSize 14
Set Width 960
Set Height 480

Hide
Type "export PATH=$PWD/build/make:$PATH && clear"
Enter
Show

Type "tuish example/canvas.tcl"
Sleep 300ms
Enter
Sleep 4s
Ctrl+q
Sleep 500ms
