"""*.tkui.jsonの画面を編集するデザイナー。

    python3 -m tktuiinter --pixels 8x16 designer 画面.tkui.json     端末で使う
    python3 designer 画面.tkui.json                                 ウィンドウで使う
"""
import os
import sys

from app import App


def main():
    args = sys.argv[1:]
    if len(args) > 1 or args[:1] in (["-h"], ["--help"]):
        print(__doc__)
        return 0 if args[0] in ("-h", "--help") else 2
    if args and not os.path.isfile(args[0]):
        print(f"tkdesign: {args[0]}: ファイルがありません", file=sys.stderr)
        return 1
    App(*args).mainloop()
    return 0


if __name__ == "__main__":
    sys.exit(main())
