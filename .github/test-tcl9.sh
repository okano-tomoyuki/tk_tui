#!/bin/bash
# Tcl 9でビルドしてTclのテストを動かす。build.ymlから、リポジトリを/ioに置いてDebian trixieのコンテナで呼ぶ。
#   docker run --rm -e LANG=C.UTF-8 -v "$PWD:/io" -w /io debian:trixie .github/test-tcl9.sh
# DebianのTcl 9はtcl9.0-dev(pkg-configの名前もtcl9.0)。libtommathとzlibは、pkg-configがTclの依存として求める。
set -euo pipefail
apt-get update -qq
DEBIAN_FRONTEND=noninteractive apt-get install -y -qq build-essential pkg-config tcl9.0-dev libtommath-dev zlib1g-dev >/dev/null
echo "Tcl $(echo 'puts [info patchlevel]' | tclsh9.0)"
make TCL_PC=tcl9.0 BUILD=build/make-tcl9 CFLAGS="-O2 -g -Werror" test
