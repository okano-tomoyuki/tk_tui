"""python -m tktuiinter app.py ?引数...? / python -m tktuiinter -m モジュール ?引数...?"""
import os
import runpy
import sys

from . import _loader


def main():
    _loader.replace_tkinter()
    args = sys.argv[1:]
    if not args or args[0] in ("-h", "--help"):
        print("usage: python -m tktuiinter [-m module | file.py] [args ...]")
        return 0 if args else 2
    if args[0] == "-m":
        if len(args) < 2:
            print("tktuiinter: -m needs a module name", file=sys.stderr)
            return 2
        sys.argv = args[1:]
        runpy.run_module(args[1], run_name="__main__", alter_sys=True)
    else:
        sys.argv = args
        sys.path[0] = os.path.dirname(os.path.abspath(args[0]))
        runpy.run_path(args[0], run_name="__main__")
    return 0


sys.exit(main())
