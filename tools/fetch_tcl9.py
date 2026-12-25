"""Tcl 9の公式のソースを取ってきて、Tcl 9用の拡張を作るのに要る部分(ヘッダとスタブのソース)だけを展開する。

Makefileのpython-tcl9から呼ぶ。Tcl 9のパッケージが無い環境(wheelを作るmanylinuxのコンテナ、MSYS2など)でも、
Tcl 9で読み込める拡張を作れるようにするためのもの。版とSHA-256はMakefileで固定する。

    python tools/fetch_tcl9.py 9.0.4 <sha256> build/tcl9
"""
import hashlib
import os
import sys
import tarfile
import urllib.request

URL = "https://prdownloads.sourceforge.net/tcl/tcl%s-src.tar.gz"
# 展開するもの。generic(tcl.hとスタブのソース)、unixとwin(環境ごとのヘッダ)、libtommath(tclTomMath.hが使う)、ライセンス
PARTS = ("generic/", "unix/", "win/", "libtommath/", "license.terms")


def main(version, sha256, dest):
    os.makedirs(dest, exist_ok=True)
    archive = os.path.join(dest, "tcl%s-src.tar.gz" % version)
    if not os.path.exists(archive):
        print("downloading %s" % (URL % version), file=sys.stderr)
        with urllib.request.urlopen(URL % version, timeout=120) as r:
            data = r.read()
        with open(archive + ".part", "wb") as f:
            f.write(data)
        os.replace(archive + ".part", archive)
    with open(archive, "rb") as f:
        digest = hashlib.sha256(f.read()).hexdigest()
    if digest != sha256:
        os.remove(archive)
        sys.exit("%s: SHA-256 mismatch (got %s, expected %s)" % (archive, digest, sha256))
    top = "tcl%s/" % version
    with tarfile.open(archive) as t:
        members = [m for m in t.getmembers()
                   if m.name.startswith(top) and m.name[len(top):].startswith(PARTS) and (m.isfile() or m.isdir())]
        if hasattr(tarfile, "data_filter"):
            t.extractall(dest, members, filter="data")
        else:
            t.extractall(dest, members)


if __name__ == "__main__":
    if len(sys.argv) != 4:
        sys.exit(__doc__)
    main(*sys.argv[1:])
