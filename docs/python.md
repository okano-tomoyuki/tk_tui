# Using tuitk from Python

English | [日本語](ja/python.md)

The Python package `tuitkinter` runs existing tkinter programs in the terminal.

![A tkinter program in the terminal](images/python.gif)

## Installing

```sh
pip install tuitkinter
```

Requirements:

- Python 3.8 or later with the standard `tkinter` and Tcl/Tk 8.6 (Debian/Ubuntu: `sudo apt install python3-tk`)
- Linux: an xterm-compatible terminal. Windows: Command Prompt or Windows Terminal. macOS: Terminal.app, iTerm2 and
  so on (see [Terminals](usage.md#terminals))

There is one wheel per platform, regardless of the Python version:

| Platform | Package |
|---|---|
| Linux x86_64, ARM64 (glibc 2.17 or later: almost every distribution in use today) | wheel |
| Windows x64 (the python.org Python) | wheel |
| macOS 11 or later, Apple Silicon | wheel |
| Others (MSYS2's Python, musl-based Linux and so on) | built from the sdist by pip |

Building from the sdist needs a C compiler, make, pkg-config and the Tcl development files
(Debian/Ubuntu: `sudo apt install build-essential pkg-config tcl-dev`;
macOS: `brew install tcl-tk@8 pkgconf` and `PKG_CONFIG_PATH=$(brew --prefix tcl-tk@8)/lib/pkgconfig`;
MSYS2: `pacman -S make mingw-w64-x86_64-gcc mingw-w64-x86_64-pkgconf mingw-w64-x86_64-tcl`).

To build the packages yourself from a clone of the repository:

```sh
make wheel                                 # builds wheels in dist/ (on MSYS2: for the python.org Python and for MSYS2's)
make sdist                                 # builds the sdist in dist/
pip install --find-links dist tuitkinter   # the right one is chosen
```

## Running a program

```sh
python3 -m tuitkinter app.py                    # app.py is not modified
python3 -m tuitkinter --pixels 8x16 app.py      # for programs that give sizes in pixels
python3 -m tuitkinter --root zoomed app.py      # fill the terminal (normal, zoomed or fullscreen)
```

With `python3 -m tuitkinter`, everything is shown in the terminal, including what libraries use. Output of `print`
while the screen is in use is shown after the program ends.

## Replacing the import

To switch in the program itself, replace the import:

```python
import tuitkinter as tk          # instead of: import tkinter as tk
from tuitkinter import ttk, messagebox
```

Only the files you change use the terminal. `import tkinter` in other files still opens windows, and both can be used
at the same time. Only one terminal `Tk()` can be open at a time.

## Programs sized in pixels

Programs that give sizes in pixels (a `Frame` with `width=300` and so on) do not fit on the screen as they are,
because one pixel becomes one character. Telling how many pixels make one character gives a layout close to the
original:

```sh
python3 -m tuitkinter --pixels 8x16 example/customers.py
```

In the program, call `tk.pixelcell(8, 16)` before `Tk()`.

## Pillow images

Pillow's `ImageTk` is not supported. `python3 -m tuitkinter` reports an error with an explanation, but if you replaced
the import, passing a terminal window as `master` crashes Python on Windows. To show JPEG and other images, convert
them to PNG and pass them to the standard `PhotoImage`:

```python
buf = io.BytesIO()
im.save(buf, "PNG")                        # im: an image opened with Image.open(...)
photo = tk.PhotoImage(data=buf.getvalue())
```

The environment variables in [Using tuitk](usage.md#environment-variables) work from Python too.
