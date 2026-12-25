# Development

English | [日本語](ja/development.md)

## Building

| Environment | Requirements |
|---|---|
| Linux (Ubuntu/Debian) | `sudo apt install build-essential pkg-config tcl-dev` |
| macOS (Homebrew) | `brew install tcl-tk@8 pkgconf`, then `export PKG_CONFIG_PATH="$(brew --prefix tcl-tk@8)/lib/pkgconfig"` (Tcl 8.6; the `tcl-tk` formula is Tcl 9) |
| Windows (MSYS2 MINGW64) | `pacman -S make mingw-w64-x86_64-gcc mingw-w64-x86_64-pkgconf mingw-w64-x86_64-tcl` (and `mingw-w64-x86_64-cmake` for CMake) |

```sh
make && make test                                  # output goes to build/make
cmake -S . -B build/cmake && cmake --build build/cmake && ctest --test-dir build/cmake
make python && make python-test                    # the Python package in build/python
```

If pkg-config knows Tcl under a different name, specify it, as in `make TCL_PC=tcl86`.

## Tests

- `make test` runs the Tcl tests with the headless backend (`TUITK_BACKEND=headless`, `TUITK_SIZE=80x24`).
- `make SAN=1 test` runs them with AddressSanitizer and UndefinedBehaviorSanitizer.
- `make TCL_PC=tcl9.0 BUILD=build/make-tcl9 test` builds and runs them with Tcl 9 (Debian: `tcl9.0-dev`).
- `make python-tcl9` also builds the Python package's extension for Tcl 9 (`libtuitk9.so`, `tuitk9.dll`). It downloads
  the official Tcl 9 source once (the version and SHA-256 are fixed in the Makefile) and uses only its headers and stub
  library. The wheels hold both extensions.
- `make CC=clang BUILD=build/make-clang test` builds and runs them with clang. CI does this too, and builds with CMake,
  both with `-Werror`.
- `make python-test` tests the Python package and the designer.
- `test/compare` compares layouts with real Tk.

`make test` also compares whole screens of representative layouts with saved copies (`test/snapshots`). After an
intended change in appearance, save them again with `make snapshot-update` and check the changes with `git diff`.
`make snapshot-html` produces an HTML page (`build/snapshots/index.html`) that shows saved and differing screens side by side.

## Formatting

The C source format is defined by `.clang-format`. Because the result depends on the clang-format version, the version
is pinned (`pip install clang-format==23.1.8`). `make format` formats the sources and `make format-check` checks them.
Table-like initializers are wrapped in `/* clang-format off */` and `/* clang-format on */`.

## Embedded files

After editing `library/tuitk.tcl` (standard bindings and dialogs), run `tools/embed.sh`. After editing
`library/web.html` (the page for the browser backend), run `tools/embed_web.sh`.

## Animated images in the documentation

The GIFs in `docs/images` are recorded from the scripts in `docs/tapes` with [vhs](https://github.com/charmbracelet/vhs),
which also needs ttyd and ffmpeg (and tmux for `attach.tape`). After changing an example, record them again from the repository root:

```sh
make demo-gifs
```
