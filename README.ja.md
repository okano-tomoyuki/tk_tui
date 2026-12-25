# tuitk

[English](README.md) | 日本語

[![PyPI](https://img.shields.io/pypi/v/tuitkinter)](https://pypi.org/project/tuitkinter/)
[![License: MIT](https://img.shields.io/badge/license-MIT-blue)](LICENSE)

**そのTkアプリを、そのまま端末で。**

tuitkは、端末で動くクロスプラットフォームのTkです。Tcl/Tkのスクリプトもtkinterのプログラムも、コードを変えずに
Linux、Windows、macOSの端末で動きます。SSHの先でも、コンテナの中でも、組み込みのボードでも。窓はドラッグで動かせ、
最大化も最小化もできます。

![端末で動くウィジェットの一覧](docs/images/widgets.gif)

- **プログラムはそのまま。** 既存のtkinterのプログラムは`python -m tuitkinter app.py`で動きます。
  Tcl/Tkのスクリプトは、`wish`の代わりに`tuish`で動かします。
- **中身は本物のTcl。** 作り直したのはTkだけで、C99で書いています。Tclのインタプリタは、今お使いのものです。
- **見慣れたウィジェット。** Tkとttkのウィジェット、`ttk::style`、メニュー、標準のダイアログ、画像、点字で描く`canvas`。
- **端末の中のデスクトップ。** 重なる窓、タスクバー、マウス、クリップボード、日本語などの幅の広い文字。
- **Linux、Windows、macOS。** xterm互換の端末、コマンドプロンプト、Windows Terminal、ターミナル.appで動きます。ブラウザに表示することもできます(試作)。
- **動かしたまま変えられる。** 動いているプログラムに別の端末からつないで、PythonやTclを実行できます。
  再起動せずに、ウィジェットを変え、変数を調べ、関数を呼べます。

## 動かしたまま変える

TclもPythonもインタプリタなので、動いているプログラムに新しいコードを渡せます。`--allow-attach`を付けて起動し、
別の端末から`--attach`でつなぐと、打った行がその場で動いているプログラムの中で実行されます。`exit()`で切っても、
プログラムは動き続けます。

```sh
python3 -m tuitkinter --allow-attach=demo app.py   # 一方の端末で(先にTUITK_ATTACH_PASSWORDを設定する)
python3 -m tuitkinter --attach demo                # 別の端末で
```

![動いているtkinterのプログラムに、別の端末からつなぐ](docs/images/attach.gif)

つなげるのは、同じマシンの同じユーザーだけで、パスワードも要ります。`tuish`でも同じように使え、`--console`を
付けるとF12でプログラムの中にコンソールが開きます。詳しくは[別の端末からつなぐ](docs/ja/usage.md#別の端末からつなぐ)を参照してください。

## 導入

### Python(tkinter)

```sh
pip install tuitkinter
python3 -m tuitkinter app.py                  # app.pyは変更不要
python3 -m tuitkinter --pixels 8x16 app.py    # 大きさをピクセルで指定しているプログラム
```

![変更していないtkinterのプログラムを端末で動かす](docs/images/python.gif)

Python 3.8以降と、標準の`tkinter`が必要です(Debian/Ubuntuでは`sudo apt install python3-tk`)。
Linux(x86_64、ARM64)、Windows(x64)、macOS(Apple Silicon)にはwheelがあり、それ以外の環境では、pipがソースからビルドします。
詳しくは[Pythonからの利用](docs/ja/python.md)を見てください。

### Tcl/Tk(tuish)

ソースからビルドします。Cコンパイラ、make、pkg-config、Tclの開発用ファイル(Tcl 8.6か、Tcl 9)が必要です。

```sh
sudo apt install build-essential pkg-config tcl-dev    # Debian/Ubuntu
# MSYS2(MINGW64): pacman -S make mingw-w64-x86_64-gcc mingw-w64-x86_64-pkgconf mingw-w64-x86_64-tcl

git clone https://github.com/okano-tomoyuki/tuitk.git
cd tuitk
make
build/make/tuish example/widgets.tcl
```

最初のスクリプト:

```tcl
label .l -text "名前"
entry .e -textvariable name
button .b -text 挨拶 -command {tk_messageBox -message "こんにちは、$name さん"}
pack .l .e .b
```

```
                       ┌─ Info ───────────────[x]┐
                       │                         │
                       │  こんにちは、太郎 さん  │
                       │                         │
                       │       [   Ok   ]        │
                       │                         │
                       └─────────────────────────┘
```

### C

`Tk_Init`の代わりに`Tuitk_Init`を呼び、libtkの代わりにtuitkをリンクします。既存のコードは、`include/tuitk_compat`を
使えばソースを変えずにビルドできます。詳しくは[Cからの利用](docs/ja/usage.md#cからの利用)を見てください。

## ギャラリー

| 窓とタスクバー | canvas |
|---|---|
| ![窓とタスクバー](docs/images/windows.gif) | ![canvas](docs/images/canvas.gif) |

## 対応状況

- Tk: `frame` `labelframe` `toplevel` `label` `message` `button` `checkbutton` `radiobutton` `entry` `spinbox` `listbox` `scrollbar` `scale` `panedwindow` `text` `canvas` `menu` `menubutton`
- ttk: `frame` `labelframe` `label` `button` `checkbutton` `radiobutton` `entry` `combobox` `spinbox` `menubutton` `notebook` `panedwindow` `progressbar` `scale` `scrollbar` `separator` `sizegrip` `treeview`
- 画像: `image create photo`(PNG、GIF、PPM/PGM)と`image create bitmap`(XBM)。sixelに対応する端末では画素のまま描く
- フォント: `font`コマンドに対応。表示に出るのは太字・斜体・下線・取り消し線で、書体と大きさは変わらない
- `ttk::style`: 色・文字飾り・余白などを反映(画像で描く部品は描かない)
- 対応しない: canvasの`postscript`と`-stipple`、Pillowの`ImageTk`([代わりの書き方](docs/ja/python.md#pillowの画像))

tuitkは開発の初期の段階です。不具合の報告や感想をお待ちしています。

## 文書

- [使い方](docs/ja/usage.md): 端末、キー、窓、画像、canvas、ブラウザでの表示、環境変数
- [Pythonからの利用](docs/ja/python.md): 導入、実行、importの置き換え、Pillowの画像
- [デザイナー](docs/ja/designer.md): 画面の編集とVimからの利用(開発中)
- [開発](docs/ja/development.md): ビルド、テスト、整形
- [変更履歴](CHANGELOG.md)(英語)

## ライセンス

[MIT](LICENSE)。`src/tuitk_grid.c`、`src/widgets/panedwindow.c`、`src/widgets/canvas.c`、`canvitem.c`、`canvgeom.c`の一部はTkの実装に基づきます([Tkのライセンス](thirdparty/LICENSE-tk.txt))。
