# Attach to a running tkinter program from another terminal and change it as it runs.
# Run from the repository root (needs tmux): vhs docs/tapes/attach.tape
Output docs/images/attach.gif
Set Shell bash
Set FontFamily "DejaVu Sans Mono"
Set Padding 16
Set Framerate 20
Set TypingSpeed 40ms
Set FontSize 13
Set Width 1000
Set Height 860

Hide
Type "export PYTHONPATH=$PWD/build/python TUITK_ATTACH_PASSWORD=secret COLORTERM=truecolor && clear"
Enter
Type "tmux -L tuitk-gif -f docs/tapes/attach.tmux.conf new-session \; split-window -v -l 14 \; select-pane -t 0"
Enter
Sleep 1s
Show

Type "python3 -m tuitkinter --pixels 9x18 --allow-attach=demo example/customers.py"
Sleep 300ms
Enter
Sleep 2s
Ctrl+B
Type "o"
Sleep 300ms
Type "python3 -m tuitkinter --attach demo"
Sleep 300ms
Enter
Sleep 1500ms
Type `app.title("Customers (live)")`
Enter
Sleep 1200ms
Type `for b in app.winfo_children()[0].winfo_children(): b["bg"] = "#c0392b"`
Enter
Enter
Sleep 1200ms
Type `app.list.insert("", "end", values=("Frank", 31, "frank@example.com"))`
Enter
Sleep 1200ms
Type `app.detail.set("Changed from another terminal")`
Enter
Sleep 1500ms
Type "exit()"
Enter
Sleep 2s

Hide
Type "tmux -L tuitk-gif kill-server"
Enter
