#!/bin/sh
# 配置計算とウィジェットの内部状態が、本物のTkと一致するか確かめる。
# wishと、X等のディスプレイが必要。
# 使い方: run.sh path/to/tuish ?件数? ?最初の番号?
here=$(cd "$(dirname "$0")" && pwd)
tuish=${1:?usage: run.sh path/to/tuish ?count? ?first?}
shift
tmp=$(mktemp -d) || exit 1
trap 'rm -rf "$tmp"' EXIT
status=0
for script in layout model; do
    ${WISH:-wish} "$here/$script.tcl" "$@" > "$tmp/tk" || exit 1
    TUITK_BACKEND=headless TUITK_SIZE=300x200 "$tuish" "$here/$script.tcl" "$@" > "$tmp/tui" || exit 1
    if diff "$tmp/tk" "$tmp/tui" > "$tmp/diff"; then
        echo "OK: $script: $(wc -l < "$tmp/tk") lines match"
    else
        head -20 "$tmp/diff"
        echo "NG: $script: $(grep -c '^<' "$tmp/diff") of $(wc -l < "$tmp/tk") lines differ"
        status=1
    fi
done
exit $status
