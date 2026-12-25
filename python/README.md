# tuitkinter

Run Tkinter programs in the terminal, unchanged, on Linux and Windows. No window system or display is needed.

```sh
python -m tuitkinter app.py                  # app.py is not modified
python -m tuitkinter --pixels 8x16 app.py    # for programs that specify sizes in pixels
python -m tuitkinter --root zoomed app.py    # fill the terminal (normal, zoomed or fullscreen)
```

Or replace the import:

```python
import tuitkinter as tk                      # instead of: import tkinter as tk
from tuitkinter import ttk, messagebox

tk.pixelcell(8, 16)                          # optional; same as --pixels, call it before Tk()
root = tk.Tk()
```

Only the files you change use the terminal. `import tkinter` in other files still opens windows, and both can be
used in the same process. With `python -m tuitkinter`, every use of tkinter in the program goes to the terminal.

Requirements:

- Python 3.8 or later with the standard `tkinter`, on Tcl 8.6 or 9 (Debian/Ubuntu: `sudo apt install python3-tk`)
- Linux: an xterm-compatible terminal. Windows: Command Prompt or Windows Terminal (not mintty)

Output from `print` is shown after the program leaves the screen. `filedialog`, `messagebox` and `colorchooser`
work. `ttk.Style` applies colors, bold/italic/underline, padding and
alignment; image-based elements are not drawn, and built-in themes such as `clam` keep the terminal's colors. Only one terminal `Tk()` can be open at a time.

Pillow's `ImageTk` is not supported: `python -m tuitkinter` reports an error. If you replaced the
import instead, passing a terminal window as `master` crashes Python on Windows. To show a Pillow image, convert it to PNG and use the standard `PhotoImage`:

```python
buf = io.BytesIO()
im.save(buf, "PNG")                        # im: an image opened with Image.open(...)
photo = tk.PhotoImage(data=buf.getvalue())
```
