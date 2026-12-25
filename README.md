# tuitk

English | [日本語](README.ja.md)

[![PyPI](https://img.shields.io/pypi/v/tuitkinter)](https://pypi.org/project/tuitkinter/)
[![License: MIT](https://img.shields.io/badge/license-MIT-blue)](LICENSE)

**Your Tk apps, right in the terminal.**

tuitk is a cross-platform Tk for the terminal. Tcl/Tk scripts and tkinter programs run unchanged in terminals on Linux,
Windows and macOS — over SSH, in containers, on embedded boards — with windows you can drag, maximize and minimize.

![The widget tour running in a terminal](docs/images/widgets.gif)

- **Unchanged programs.** `python -m tuitkinter app.py` runs an existing tkinter program as it is.
  Tcl/Tk scripts run with `tuish` instead of `wish`.
- **Real Tcl underneath.** Only Tk is reimplemented, in C99. The Tcl interpreter is the one you already have.
- **Familiar widgets.** Classic Tk and ttk widgets, `ttk::style`, menus, standard dialogs, images and a `canvas`
  drawn with Braille characters.
- **A desktop in the terminal.** Overlapping windows, a taskbar, the mouse, the clipboard and wide characters (CJK).
- **Linux, Windows and macOS.** Any xterm-compatible terminal, Command Prompt, Windows Terminal and Terminal.app.
  It can also show the screen in a browser (prototype).
- **Change it while it runs.** Attach to a running program from another terminal and run Python or Tcl in it:
  change widgets, inspect variables and call functions without restarting.

## Change it while it runs

Tcl and Python are interpreters, so a running program can take new code. Start it with `--allow-attach`, attach from
another terminal with `--attach`, and every line runs in the live program. `exit()` detaches and leaves it running.

```sh
python3 -m tuitkinter --allow-attach=demo app.py   # in one terminal (set TUITK_ATTACH_PASSWORD first)
python3 -m tuitkinter --attach demo                # in another
```

![Attaching to a running tkinter program from another terminal](docs/images/attach.gif)

Only the same user on the same machine can attach, with a password. `tuish` works the same way, and `--console`
opens a console inside the program with F12. See [Attaching from another terminal](docs/usage.md#attaching-from-another-terminal).

## Install

### Python (tkinter)

```sh
pip install tuitkinter
python3 -m tuitkinter app.py                  # app.py is not modified
python3 -m tuitkinter --pixels 8x16 app.py    # for programs that give sizes in pixels
```

![An unmodified tkinter program in the terminal](docs/images/python.gif)

You need Python 3.8 or later with the standard `tkinter` (on Debian/Ubuntu, `sudo apt install python3-tk`).
Wheels are provided for Linux (x86_64, ARM64), Windows (x64) and macOS (Apple Silicon); on other platforms pip builds from source.
See [Using tuitk from Python](docs/python.md) for details.

### Tcl/Tk (tuish)

Build from source. You need a C compiler, make, pkg-config and the Tcl development files (Tcl 8.6, or Tcl 9).

```sh
sudo apt install build-essential pkg-config tcl-dev    # Debian/Ubuntu
# MSYS2 (MINGW64): pacman -S make mingw-w64-x86_64-gcc mingw-w64-x86_64-pkgconf mingw-w64-x86_64-tcl

git clone https://github.com/okano-tomoyuki/tuitk.git
cd tuitk
make
build/make/tuish example/widgets.tcl
```

A first script:

```tcl
label .l -text "Name"
entry .e -textvariable name
button .b -text Greet -command {tk_messageBox -message "Hello, $name!"}
pack .l .e .b
```

```
                       ┌─ Info ──────[x]┐
                       │                │
                       │  Hello, Taro!  │
                       │                │
                       │   [   Ok   ]   │
                       │                │
                       └────────────────┘
```

### C

Call `Tuitk_Init` instead of `Tk_Init` and link tuitk instead of libtk. Existing code builds without source changes
through `include/tuitk_compat`. See [Using tuitk from C](docs/usage.md#using-tuitk-from-c).

## Gallery

| Windows and the taskbar | canvas |
|---|---|
| ![Windows and the taskbar](docs/images/windows.gif) | ![canvas](docs/images/canvas.gif) |

## What works

- Tk: `frame` `labelframe` `toplevel` `label` `message` `button` `checkbutton` `radiobutton` `entry` `spinbox` `listbox` `scrollbar` `scale` `panedwindow` `text` `canvas` `menu` `menubutton`
- ttk: `frame` `labelframe` `label` `button` `checkbutton` `radiobutton` `entry` `combobox` `spinbox` `menubutton` `notebook` `panedwindow` `progressbar` `scale` `scrollbar` `separator` `sizegrip` `treeview`
- Images: `image create photo` (PNG, GIF, PPM/PGM) and `image create bitmap` (XBM), drawn with their own pixels in
  terminals that support sixel
- Fonts: the `font` command. Bold, italic, underline and overstrike are shown; the typeface and size do not change
- `ttk::style`: colors, text attributes and padding (image-based elements are not drawn)
- Not supported: canvas `postscript` and `-stipple`, Pillow's `ImageTk` ([alternative](docs/python.md#pillow-images))

tuitk is in early development. Bug reports and feedback are welcome.

## Documentation

- [Using tuitk](docs/usage.md): terminals, keys, windows, images, canvas, the browser backend, environment variables
- [Using tuitk from Python](docs/python.md): installing, running, replacing the import, Pillow images
- [Designer](docs/designer.md): an editor for screens, and using it from Vim (in development)
- [Development](docs/development.md): building, tests, formatting
- [Changelog](CHANGELOG.md)

## License

[MIT](LICENSE). Parts of `src/tuitk_grid.c`, `src/widgets/panedwindow.c`, `src/widgets/canvas.c`, `canvitem.c` and
`canvgeom.c` are based on the Tk implementation ([Tk license](thirdparty/LICENSE-tk.txt)).
