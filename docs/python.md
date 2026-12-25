# Using tuitk from Python

English | [日本語](ja/python.md)

The Python package `tuitkinter` runs existing tkinter programs in the terminal.

![A tkinter program in the terminal](images/python.gif)

## Installing

```sh
pip install tuitkinter
```

Requirements:

- Python 3.8 or later with the standard `tkinter`, on Tcl/Tk 8.6 or 9 (Debian/Ubuntu: `sudo apt install python3-tk`).
  Each wheel holds an extension for Tcl 8.6 and one for Tcl 9, and the one matching your `tkinter` is loaded, so
  Homebrew's Python and Fedora's (Tcl/Tk 9) work as well as the python.org one (Tcl/Tk 8.6). On Tcl 9, tuitk reports the
  same Tk version as the Tcl it runs in, as Tk itself does
- Linux: an xterm-compatible terminal. Windows: Command Prompt or Windows Terminal. macOS: Terminal.app, iTerm2 and
  so on (see [Terminals](usage.md#terminals))

There is one wheel per platform, regardless of the Python version:

| Platform | Package |
|---|---|
| Linux x86_64, ARM64 (glibc 2.17 or later: almost every distribution in use today) | wheel |
| Linux 32-bit ARM, armv7l (glibc 2.28 or later: Raspberry Pi OS, Debian 10 and later, and so on) | wheel |
| Linux x86_64, ARM64, armv7l with musl 1.2 or later (Alpine Linux 3.13 and later, and so on) | wheel |
| Windows x64 (the python.org Python) | wheel |
| macOS 11 or later, Apple Silicon | wheel |
| Others (MSYS2's Python and so on) | built from the sdist by pip |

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

Without a program, `python3 -m tuitkinter` opens an empty window and a Python console, where `tk` (tkinter) and
`root` are ready to use. With `--console`, F12 opens a Python console in the running program: code runs in the
program's own namespace (its global variables), between its events, and `print` output appears in the console.
`input()` is an error there, because the terminal is used by the screen.

```sh
python3 -m tuitkinter                   # an empty window and a Python console
python3 -m tuitkinter --console app.py  # F12 opens and closes a console in the running app.py
```

With `--allow-attach`, you can attach to the running program from another terminal and run Python in it, in the same
way. It works as for `tuish` ([Attaching from another terminal](usage.md#attaching-from-another-terminal)), with the
same environment variables. In the client, `exit()`, `quit()`, `detach()` and `sys.exit()` detach and leave the
program running; to end the program itself, use `root.destroy()`.

```sh
TUITK_ATTACH_PASSWORD=secret python3 -m tuitkinter --allow-attach=demo app.py  # in one terminal
python3 -m tuitkinter --attach demo                                            # in another
```

![Attaching to a running tkinter program from another terminal](images/attach.gif)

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

## Testing without a screen (experimental)

`tuitkinter.testing` runs a tkinter program on an in-memory screen, so GUI tests can run in CI without a display or a
terminal. It works with unittest and pytest, and needs no other packages. The API is experimental and may change in a
later release.

```python
import tkinter
from tuitkinter import testing

def test_save():
    with testing.Screen(80, 24) as screen:       # start before Tk()
        app = MyApp(tkinter.Tk())                 # the application keeps its plain `import tkinter`
        screen.type("hello")
        screen.press("Control-s")
        screen.click("OK")                        # clicks the middle of the text "OK" on the screen
        screen.wait_for("Saved")                  # waits for work done with after()
        assert "hello" in screen.text()
```

Inside `Screen`, `import tkinter` gives the terminal version, and leaving it restores the standard one. Import the
application inside the `with` block (or inside the test function), because a module imported earlier keeps the
standard tkinter. Alternatively, run the whole test suite with `python3 -m tuitkinter -m pytest`. On leaving, the
first `Tk()` window is destroyed, so each test starts afresh.

| Method | Does |
|---|---|
| `text()`, `lines()` | The screen as a string, or as a list of lines (trailing spaces removed) |
| `find(text)` | The position `(x, y)` of `text`, or `None`. Wide characters count as two columns |
| `cell(x, y)` | A `Cell` with `char`, `width`, `fg`, `bg` and `attrs` (`bold`, `underline`, `reverse` and so on) |
| `type(text)` | Types the text. `\n` is sent as Return and `\t` as Tab |
| `press(key)`, `release(key)` | Presses or releases a key: a Tk keysym or a character, with `Control-`, `Shift-` or `Alt-` |
| `click(target, button=1)` | Clicks a text on the screen, or a position `(x, y)` |
| `scroll(target, delta)` | Turns the mouse wheel: up when `delta` is positive |
| `resize(width, height)` | Changes the screen size, as when the terminal is resized |
| `wait_for(text, timeout=2.0)` | Processes events until `text` appears, and returns its position |
| `update()` | Processes pending events. Every method above does this already |
| `root` | The first `Tk()` window |

An exception raised in a callback (a `command`, a binding, `after`) is raised again from the method that caused it,
so the test fails where it should. Pass `raise_errors=False` to only print it, as tkinter does. Other options are
`fullscreen=True` (the first window fills the screen, so positions match the window's contents) and `taskbar=False`.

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
