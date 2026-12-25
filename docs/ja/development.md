# 開発

[English](../development.md) | 日本語

## ビルド

| 環境 | 必要なもの |
|---|---|
| Linux (Ubuntu/Debian) | `sudo apt install build-essential pkg-config tcl-dev` |
| macOS (Homebrew) | `brew install tcl-tk@8 pkgconf`のあと`export PKG_CONFIG_PATH="$(brew --prefix tcl-tk@8)/lib/pkgconfig"`(Tcl 8.6。`tcl-tk`はTcl 9) |
| Windows (MSYS2 MINGW64) | `pacman -S make mingw-w64-x86_64-gcc mingw-w64-x86_64-pkgconf mingw-w64-x86_64-tcl`(CMakeを使うなら`mingw-w64-x86_64-cmake`も) |

```sh
make && make test                                  # 出力先は build/make
cmake -S . -B build/cmake && cmake --build build/cmake && ctest --test-dir build/cmake
make python && make python-test                    # build/python にPythonのパッケージ
```

pkg-configでのTclの名前が違う環境では、`make TCL_PC=tcl86`のように指定します。

## テスト

- `make test`は、Tclのテストを画面を持たないバックエンドで実行します(`TUITK_BACKEND=headless`、`TUITK_SIZE=80x24`)。
- `make SAN=1 test`は、AddressSanitizerとUndefinedBehaviorSanitizer付きで実行します。
- `make TCL_PC=tcl9.0 BUILD=build/make-tcl9 test`は、Tcl 9でビルドして実行します(Debianでは`tcl9.0-dev`)。
- `make python-tcl9`は、Pythonのパッケージの、Tcl 9用の拡張(`libtuitk9.so`、`tuitk9.dll`)も作ります。Tcl 9の公式の
  ソースを一度だけ取ってきて(版とSHA-256はMakefileで固定)、そのヘッダとスタブのライブラリだけを使います。wheelには
  両方の拡張が入ります。
- `make CC=clang BUILD=build/make-clang test`は、clangでビルドして実行します。CIでは、これとCMakeでのビルドを、
  どちらも`-Werror`付きで行います。
- `make python-test`は、Pythonのパッケージとデザイナーをテストします。
- `test/compare`で、本物のTkと配置を比べます。

`make test`は、代表的な画面を丸ごと保存したもの(`test/snapshots`)とも比べます。見た目を意図して変えたときは、
`make snapshot-update`で保存し直し、`git diff`で変わった所を確かめてください。`make snapshot-html`で、
保存した画面と、違った画面を並べたHTML(`build/snapshots/index.html`)ができます。

## 整形

Cのソースの書式は`.clang-format`で決めています。clang-formatの版で整形の結果が変わるため、版を固定しています
(`pip install clang-format==23.1.8`)。`make format`で整え、`make format-check`で整っているかを確かめます。
表のように並べた初期化子は、`/* clang-format off */`と`/* clang-format on */`で囲みます。

## 埋め込むファイル

`library/tuitk.tcl`(標準バインディングとダイアログ)を編集したら`tools/embed.sh`を、`library/web.html`
(ブラウザで表示するときのページ)を編集したら`tools/embed_web.sh`を実行します。

## 文書のGIF

`docs/images`のGIFは、`docs/tapes`の台本から[vhs](https://github.com/charmbracelet/vhs)で撮っています
(ttydとffmpeg、`attach.tape`にはtmuxも要ります)。exampleを変えたら、リポジトリの最上位で撮り直します。

```sh
make demo-gifs
```
