"""*.tkui.jsonの画面を編集するデザイナー。

    python3 -m tktuiinter --pixels 8x16 designer [オプション] 画面.tkui.json    端末で使う
    python3 designer [オプション] 画面.tkui.json                                ウィンドウで使う

オプション(エディタから開くときに使う):
    --jump ファイル     処理のコードへ移動(F4)したら、場所をJSONでこのファイルに書いて終わる
    --language 言語     処理を探す言語(python、cpp、zig、tcl)。省くと、いくつもあるときに尋ねる
"""
import os
import sys

from app import App


def main():
    args, options = sys.argv[1:], {}
    if args[:1] in (["-h"], ["--help"]):
        print(__doc__)
        return 0
    while args[:1] in (["--jump"], ["--language"]) and len(args) > 1:
        options[args[0][2:]] = args[1]
        args = args[2:]
    if len(args) > 1 or args[:1] and args[0].startswith("-") or options.get("language", "python") not in (
            "python", "cpp", "zig", "tcl"):
        print(__doc__)
        return 2
    if args and not os.path.isfile(args[0]):
        print(f"tkdesign: {args[0]}: ファイルがありません", file=sys.stderr)
        return 1
    App(*args, **options).mainloop()
    return 0


if __name__ == "__main__":
    sys.exit(main())
