#!/bin/sh
# PythonのコンテナにTkを入れ、dist/のwheelを入れてtest/test_python.pyを動かす。build.ymlから、リポジトリを/ioに置いて呼ぶ。
#   docker run --rm --platform linux/arm/v7 -v "$PWD:/io" -w /io python:3.12-alpine .github/test-wheel.sh
# 公式のPythonのイメージは、_tkinterはあるがTkの共有ライブラリが無いので、Alpineはapk、Debianはaptで入れる。
# Fedora(fedora:latest)は、tkinterがTcl/Tk 9なので、Tcl 9用の拡張を試すのに使う。
set -eu
if command -v apk >/dev/null; then
    apk add -q tk
elif command -v dnf >/dev/null; then
    dnf install -y -q python3-tkinter python3-pip >/dev/null
else
    apt-get update -qq
    DEBIAN_FRONTEND=noninteractive apt-get install -y -qq libtk8.6 >/dev/null
fi
PY="$(command -v python || command -v python3)"
echo "Python $("$PY" -c 'import platform, _tkinter; print(platform.python_version(), platform.machine(), *platform.libc_ver(), "Tcl", _tkinter.TCL_VERSION)')"
"$PY" -m pip install -q --root-user-action=ignore --target /tmp/site dist/*.whl
TUITKINTER_PATH=/tmp/site "$PY" test/test_python.py
