# tktuiinter

Run Tkinter programs in the terminal. No X11, Wayland or other GUI environment is needed.

```sh
python -m tktuiinter app.py                  # app.py is not modified
python -m tktuiinter --pixels 8x16 app.py    # for programs that specify sizes in pixels
```

Or replace the import:

```python
import tktuiinter as tk                      # instead of: import tkinter as tk
from tktuiinter import ttk, messagebox

tk.pixelcell(8, 16)                          # optional; same as --pixels, call it before Tk()
root = tk.Tk()
```

Only the files you change use the terminal. `import tkinter` in other files still opens windows, and both can be
used in the same process. With `python -m tktuiinter`, every use of tkinter in the program goes to the terminal.

Requirements:

- Python 3.8 or later with the standard `tkinter` and Tcl 8.6 (Debian/Ubuntu: `sudo apt install python3-tk`)
- Linux: an xterm-compatible terminal. Windows: Command Prompt or Windows Terminal (not mintty)

Output from `print` is shown after the program leaves the screen. `filedialog` and `messagebox` work; the color
chooser and Pillow's `ImageTk` are not supported. `ttk.Style` applies colors, bold/italic/underline, padding and
alignment; image-based elements are not drawn, and built-in themes such as `clam` keep the terminal's colors. Only one terminal `Tk()` can be open at a time.
