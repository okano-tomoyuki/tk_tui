#!/bin/sh
# PythonのコンテナにTkを入れ、dist/のwheelを入れてtest/test_python.pyを動かす。build.ymlから、リポジトリを/ioに置いて呼ぶ。
#   docker run --rm --platform linux/arm/v7 -v "$PWD:/io" -w /io python:3.12-alpine .github/test-wheel.sh
# 公式のPythonのイメージは、_tkinterはあるがTkの共有ライブラリが無いので、Alpineはapk、Debianはaptで入れる。
set -eu
if command -v apk >/dev/null; then
    apk add -q tk
else
    apt-get update -qq
    DEBIAN_FRONTEND=noninteractive apt-get install -y -qq libtk8.6 >/dev/null
fi
echo "Python $(python -c 'import platform; print(platform.python_version(), platform.machine(), *platform.libc_ver())')"
python -m pip install -q --root-user-action=ignore --target /tmp/site dist/*.whl
TUITKINTER_PATH=/tmp/site python test/test_python.py
