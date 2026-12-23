#!/usr/bin/env bash
# CIの手順を実行し、失敗したら出力の要所をGitHubの注釈(::error::)にする。
# 注釈は実行の一覧やAPIから(ログを開く権限が無くても)読めるので、失敗の理由がすぐ分かる。
#   .github/run-and-annotate.sh <説明> <コマンド> [引数...]
# 注釈には、最初の失敗(tcltestの「==== … FAILED」、unittestの「FAIL:」「ERROR:」の行から40行)と、出力の末尾20行を入れる。
set -u
title="$1"
shift
log="$(mktemp)"
"$@" 2>&1 | tee "$log"
status=${PIPESTATUS[0]}
if [ "$status" -ne 0 ]; then
    {
        grep -m 1 -E -A 40 '^==== .* FAILED|^(FAIL|ERROR): ' "$log" && echo "..."
        tail -n 20 "$log"
    } | sed -e 's/%/%25/g' -e 's/\r//g' | awk '{ printf "%s%%0A", $0 }' > "$log.body"
    # 本文の改行は%0Aで表す。
    echo "::error title=$title::$(cat "$log.body")"
    rm -f "$log.body"
fi
rm -f "$log"
exit "$status"
