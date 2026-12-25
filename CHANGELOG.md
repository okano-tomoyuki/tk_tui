# Changelog

All notable changes to this project are recorded here. The format follows
[Keep a Changelog](https://keepachangelog.com/en/1.1.0/), and versions follow
[Semantic Versioning](https://semver.org/spec/v2.0.0.html).
The library (`TUITK_VERSION` in `include/tuitk.h`) and the Python package `tuitkinter` share the same version number.

## [Unreleased]

## [0.3.0] - 2026-12-26

### Added

- Wheels for musl-based Linux (Alpine Linux and others) on x86_64, ARM64 and armv7l, and for 32-bit ARM (armv7l)
  with glibc (Raspberry Pi OS and others). These no longer need a C compiler to install
- Tcl 9 as well as Tcl 8.6. tuitkinter works with Pythons whose `tkinter` uses Tcl/Tk 9 (Homebrew, Fedora): each
  wheel holds an extension for Tcl 8.6 and one for Tcl 9, and loads the one that matches. On Tcl 9, tuitk reports
  the same Tk version as the Tcl it runs in. Building from source works with either (`make TCL_PC=tcl9.0` on Debian)

### Fixed

- Building with CMake no longer needs the Tk headers (`tk.h`), which tuitk does not use

## [0.2.0] - 2026-12-26

### Added

- A console in the screen, like `wish`: `tuish` and `python3 -m tuitkinter` without a script open an empty window and a
  Tcl or Python console, and `--console` makes F12 open a console in a running program. Tk's `console` command is
  supported
- Attach to a running program from another terminal on the same machine and run Tcl or Python in it:
  `--allow-attach` in the program, `--attach` in the other terminal. Protected by the operating system's user
  accounts and a password (`TUITK_ATTACH_PASSWORD`), or a generated one shown on the screen. `exit`, `quit` and
  `detach` in the client detach and leave the program running
- Photo images are drawn with their own pixels in terminals that support sixel (Windows Terminal, the VS Code
  terminal and others), taking the same cells as before. `tuitk::graphics` tells whether pixels are used;
  `TUITK_GRAPHICS=off` turns this off
- The title of the front window (`wm title`) is shown as the title of the terminal, the console window or the browser
  tab (`TUITK_TITLE=off` to disable)
- `<FocusIn>` and `<FocusOut>` when the terminal, the console window or the browser tab gains or loses focus
- `tuitkinter.testing` (experimental): run tkinter programs on an in-memory screen to test them without a display,
  with `text()`, `find()`, `type()`, `press()`, `click()`, `wait_for()` and more
- `tuitk::inject resize width height` sets the screen size with the headless backend
- `<KeyRelease>` events in the Windows console, in the browser (`TUITK_BACKEND=web`), and in terminals that support the
  kitty keyboard protocol
- macOS (Apple Silicon) support, and a `macosx_11_0_arm64` wheel

## [0.1.0] - 2026-12-24

First release.

### Added

- tuitk, a library that runs Tcl/Tk scripts in the terminal, and `tuish`, a replacement for `wish`. Works in Linux
  terminals and in Command Prompt and Windows Terminal on Windows
- Tk widgets (`frame`, `button`, `entry`, `listbox`, `text`, `canvas`, `menu` and more) and ttk widgets
  (`combobox`, `notebook`, `treeview`, `progressbar` and more), with colors, text attributes and padding from `ttk::style`
- `image create photo` (PNG, GIF, PPM/PGM), `image create bitmap` (XBM) and the `font` command
- Standard dialogs such as `tk_messageBox` and `tk_getOpenFile`
- `Tuitk_Init` for use from C, and `include/tuitk_compat` for building existing Tk code without source changes
- `tuitkinter`, a Python package that runs tkinter programs in the terminal (`python -m tuitkinter app.py`).
  Distributed on PyPI as wheels for Linux (x86_64, ARM64) and Windows (x64), and as an sdist for other environments
- A backend that shows the screen in a browser (`TUITK_BACKEND=web`, prototype)

[Unreleased]: https://github.com/okano-tomoyuki/tuitk/compare/v0.3.0...HEAD
[0.3.0]: https://github.com/okano-tomoyuki/tuitk/compare/v0.2.0...v0.3.0
[0.2.0]: https://github.com/okano-tomoyuki/tuitk/compare/v0.1.0...v0.2.0
[0.1.0]: https://github.com/okano-tomoyuki/tuitk/releases/tag/v0.1.0
