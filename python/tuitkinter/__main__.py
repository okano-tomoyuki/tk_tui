"""python -m tuitkinter ?--pixels 幅x高さ? ?--root 状態? ?--console? app.py ?引数...? / ... -m モジュール ?引数...?

引数が無ければ、空の窓とPythonのコンソールを開く。
"""
import os
import re
import runpy
import sys
import types

from . import _console, _loader

USAGE = """\
usage: python -m tuitkinter [--pixels WxH] [--root STATE] [--console] [--allow-attach[=NAME]]
                            [-m module | file.py] [args ...]

Run an unmodified tkinter program in the terminal. Without a program, open an empty
window and a Python console.

  --pixels WxH   treat one character cell as WxH pixels (for example 8x16).
                 Use it for programs that specify sizes in pixels.
  --root STATE   how to show the main window: normal (default), zoomed
                 (fill the terminal) or fullscreen (no frame or title).
  --console      F12 opens and closes a Python console in the running program.
  --allow-attach[=NAME]
                 let you attach to the running program from another terminal
                 (also TUITK_ATTACH). Needs TUITK_ATTACH_PASSWORD or
                 TUITK_ATTACH_PASSWORD_FILE, or TUITK_ATTACH_AUTH=generate|none.

       python -m tuitkinter --attach [NAME]

  Attach to a running program and run Python in it."""


def fail(message):
    print("tuitkinter: " + message, file=sys.stderr)
    return 2


def block_imagetk():
    """PillowのImageTkを、強制終了ではなく説明付きのエラーにする。

    Pillowは本物のTkのCの関数を直接呼ぶので、端末版のインタプリタを渡すとWindowsではPythonごと落ちる。
    """
    def tkinit(*args):
        raise NotImplementedError(
            "tuitkinter does not support PIL.ImageTk. Convert the image to PNG and use the standard PhotoImage: "
            'buf = io.BytesIO(); im.save(buf, "PNG"); photo = tkinter.PhotoImage(data=buf.getvalue())')

    stub = types.ModuleType("PIL._imagingtk")
    stub.tkinit = tkinit
    sys.modules[stub.__name__] = stub


def main():
    args = sys.argv[1:]
    console = False
    while args and args[0].startswith("--") and args[0] not in ("--help",):
        option, equal, value = args.pop(0).partition("=")
        if option == "--console" and not equal:
            console = True
            continue
        if option == "--allow-attach":
            _loader.attach = value if equal else "on"
            continue
        if option == "--attach" and not equal:
            return _console.attach_client(args[0] if args else "")
        if option not in ("--pixels", "--root"):
            return fail("unknown option " + option)
        if not equal:
            value = args.pop(0) if args else ""
        if option == "--root":
            if value not in ("normal", "zoomed", "fullscreen"):
                return fail("--root needs normal, zoomed or fullscreen")
            _loader.root_state = value
            continue
        m = re.fullmatch(r"(\d+)x(\d+)", value)
        if not m:
            return fail("--pixels needs a size such as 8x16")
        try:
            _loader.pixelcell(*m.groups())
        except ValueError as e:
            return fail(str(e))
    if args and args[0] in ("-h", "--help"):
        print(USAGE)
        return 0
    if not args:
        block_imagetk()
        _console.interactive()
        return 0
    if console:
        _console.bind_key()
    if args[0] == "-m":
        if len(args) < 2:
            return fail("-m needs a module name")
        _loader.replace_tkinter()
        block_imagetk()
        sys.argv = args[1:]
        runpy.run_module(args[1], run_name="__main__", alter_sys=True)
    elif args[0].startswith("-"):
        return fail("unknown option " + args[0])
    else:
        _loader.replace_tkinter()
        block_imagetk()
        sys.argv = args
        sys.path[0] = os.path.dirname(os.path.abspath(args[0]))
        runpy.run_path(args[0], run_name="__main__")
    return 0


sys.exit(main())
