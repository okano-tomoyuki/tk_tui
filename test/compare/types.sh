#!/bin/sh
# tkinterの戻り値の値と型を、本物のTkとtuitkinterで比べる。画面(X)とpython3-tkが要る。
#   make python && sh test/compare/types.sh
# 何も出なければ一致。残っている違いのうち、意図したものは開発文書を参照。
cd "$(dirname "$0")/../.." || exit 1
out=$(mktemp -d) || exit 1
trap 'rm -rf "$out"' EXIT
python3 test/compare/types.py > "$out/tk" 2>&1
TUITK_BACKEND=headless TUITK_SIZE=200x80 PYTHONPATH=build/python \
    python3 -m tuitkinter test/compare/types.py > "$out/tuitk" 2>&1
diff "$out/tk" "$out/tuitk"
