#!/bin/bash
# manylinuxのコンテナの中で、Linuxのwheelをdist/に作る。build.ymlから、リポジトリを/ioに置いて呼ぶ。
#   docker run --rm -v "$PWD:/io" -w /io quay.io/pypa/manylinux_2_28_x86_64 .github/build-linux-wheel.sh
# AlmaLinux 8のtcl-develはTcl 8.6(manylinux2014のCentOS 7は8.5なので使えない)。
set -euo pipefail

dnf install -y -q tcl-devel
PYTHON=/opt/python/cp312-cp312/bin/python
make wheel PYTHON="$PYTHON"

# 名前どおりのglibcしか要求していないことと、同梱の要る共有ライブラリが無いことを確かめる(repairはしない)。
for wheel in dist/*.whl; do
    auditwheel show "$wheel"
    tag="$(basename "$wheel" .whl)"
    tag="${tag##*-}"
    auditwheel show "$wheel" | tr -s '\n ' '  ' | grep -q "is consistent with the following platform tag: \"${tag}\"" \
        || { echo "::error::$wheel is not consistent with $tag"; exit 1; }
done
