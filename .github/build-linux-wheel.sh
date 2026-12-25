#!/bin/bash
# manylinuxかmusllinuxのコンテナの中で、Linuxのwheelをdist/に作る。build.ymlから、リポジトリを/ioに置いて呼ぶ。
#   docker run --rm -v "$PWD:/io" -w /io quay.io/pypa/manylinux_2_28_x86_64 .github/build-linux-wheel.sh
# コンテナによってパッケージの道具が違う。manylinux_2_28(AlmaLinux 8)はdnf、manylinux_2_31(Ubuntu 20.04、armv7l)は
# apt、musllinux(Alpine)はapk。どれもTcl 8.6が入る(manylinux2014のCentOS 7は8.5なので使えない)。
set -euo pipefail

if command -v dnf >/dev/null; then
    dnf install -y -q tcl-devel
elif command -v apk >/dev/null; then
    apk add -q tcl-dev
else
    apt-get update -qq
    DEBIAN_FRONTEND=noninteractive apt-get install -y -qq tcl-dev >/dev/null
fi
PYTHON=/opt/python/cp312-cp312/bin/python
# Tcl 9用の拡張も入れる(Tcl 9の公式のソースから、要る部分だけを取ってきて作る)
make python-tcl9 PYTHON="$PYTHON"
make wheel PYTHON="$PYTHON"

# 名前どおりのglibcしか要求していないことと、同梱の要る共有ライブラリが無いことを確かめる(repairはしない)。
for wheel in dist/*.whl; do
    auditwheel show "$wheel"
    tag="$(basename "$wheel" .whl)"
    tag="${tag##*-}"
    auditwheel show "$wheel" | tr -s '\n ' '  ' | grep -q "is consistent with the following platform tag: \"${tag}\"" \
        || { echo "::error::$wheel is not consistent with $tag"; exit 1; }
done
