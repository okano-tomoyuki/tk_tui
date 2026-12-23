# Designer (in development)

English | [日本語](ja/designer.md)

An application that edits screens exactly as they appear in the terminal. Screen definitions (`*.tkui.json`) use the
same format as the VS Code extension tk-designer. The designer's own interface is in Japanese.

```sh
make python
PYTHONPATH=build/python python3 -m tuitkinter --pixels 8x16 designer example/signup.tkui.json
```

If the `tuitkinter` wheel is installed, `PYTHONPATH` is not needed. A terminal at least 110 columns wide is recommended.

| Task | How |
|---|---|
| Select | Click in the structure tree on the left or on the screen in the center. Esc selects the parent |
| Change a property | Press Enter on the list on the right, type, and press Enter again. Empty restores the default. Double-clicking on the screen starts editing the text |
| Add | Drag from the widget palette on the left to the screen. Enter, double-click or the Add menu adds at the selection |
| Move | Drag on the screen. Alt+arrow moves one step (with `grid`, swaps with the neighbor) |
| Delete, undo | Delete, Ctrl+Z (undo), Ctrl+Y (redo) |
| Events | In the events list on the right, name the handlers called from `command` and `bind`. "+ bind" adds an event |
| Variables | Create them from the Add menu or with "(new variable)" in `textvariable` and similar. Selecting one in the variables list on the left lets you change its name, type and initial value |
| Generate code | Ctrl+G |
| Go to handler code | F4 on an event row. Generates the code, then reports where the handler is (opens it when started from Vim). Names it if the name is empty |
| Child layout | Select a container and, in the layout section on the right, change `grid` `pack` `place` and how rows and columns grow (`weight`) |

With `grid`, dropping on an empty cell places the widget there; dropping on an occupied cell inserts a row.

Generating code (Python, C++, Zig, Tcl) requires tk-designer's `tkd` command and Node.js 24 or later. If `tkd` is not
on `PATH`, set the environment variable `TKD` to the location of `tkd` or `packages/cli/dist/cli.js`. If the screen
has no project (`*.tkproj.json`), the designer asks for a language and creates one in the screen's folder.

## Using it from Vim

Add `designer/vim` to `runtimepath`, and `:TkDesign` opens the screen definition in the current buffer in the designer
(Vim 8.2 or later with `+terminal`, or Neovim). It opens in a terminal in a new tab and, when it ends, reloads buffers
that have no unsaved changes. Pressing F4 in the designer closes it and opens the handler in the generated code.

```vim
set runtimepath+=~/tuitk/designer/vim
let g:tkdesign_env = {'PYTHONPATH': expand('~/tuitk/build/python')}   " not needed if the wheel is installed
```

| Setting | Meaning |
|---|---|
| `g:tkdesign_python` | Python command (default `python3`, `python` on Windows) |
| `g:tkdesign_language` | Language to open handlers in (`python` `cpp` `zig` `tcl`). If omitted, asks when several are generated |
| `g:tkdesign_env` | Environment variables passed to the designer (`TKD` and so on) |
