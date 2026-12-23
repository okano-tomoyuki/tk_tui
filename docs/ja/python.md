# Pythonからの利用

[English](../python.md) | 日本語

Pythonのパッケージ`tuitkinter`で、既存のtkinterのプログラムを端末で動かせます。

![変更していないtkinterのプログラムを端末で動かす](../images/python.gif)

## 導入

```sh
pip install tuitkinter
```

必要なもの:

- Python 3.8以降と、標準の`tkinter`、Tcl/Tk 8.6(Debian/Ubuntuでは`sudo apt install python3-tk`)
- Linuxではxterm互換の端末。Windowsではコマンドプロンプトか Windows Terminal。macOSではターミナル.appやiTerm2など
  ([端末](usage.md#端末)を参照)

wheelはPythonの版によらず、環境ごとに1つです。

| 環境 | 配布物 |
|---|---|
| Linux x86_64、ARM64(glibc 2.17以降。今使われているほぼすべてのディストリビューション) | wheel |
| Windows x64(python.org版のPython) | wheel |
| macOS 11以降、Apple Silicon | wheel |
| それ以外(MSYS2版のPython、muslのLinuxなど) | pipがsdistからビルドする |

sdistからのビルドには、Cコンパイラ、make、pkg-config、Tclの開発用ファイルが要ります
(Debian/Ubuntu: `sudo apt install build-essential pkg-config tcl-dev`、
macOS: `brew install tcl-tk@8 pkgconf`と`PKG_CONFIG_PATH=$(brew --prefix tcl-tk@8)/lib/pkgconfig`、
MSYS2: `pacman -S make mingw-w64-x86_64-gcc mingw-w64-x86_64-pkgconf mingw-w64-x86_64-tcl`)。

リポジトリを取得して、自分でパッケージを作ることもできます。

```sh
make wheel                                 # dist/ にwheelができる(MSYS2ではpython.org版用とMSYS2版用の2つ)
make sdist                                 # dist/ にsdistができる
pip install --find-links dist tuitkinter   # 環境に合うものが選ばれる
```

## 実行

```sh
python3 -m tuitkinter app.py                    # app.pyは変更不要
python3 -m tuitkinter --pixels 8x16 app.py      # 大きさをピクセルで指定しているプログラム
python3 -m tuitkinter --root zoomed app.py      # 端末いっぱいに出す(normal、zoomed、fullscreen)
```

`python3 -m tuitkinter`で実行すると、使っているライブラリの分も含めて、すべて端末に表示されます。
画面を使っている間の`print`は、終了後に表示されます。

## importの置き換え

プログラムの側で切り替えるときは、`import`を置き換えます。

```python
import tuitkinter as tk          # import tkinter as tk の代わり
from tuitkinter import ttk, messagebox
```

置き換えたファイルだけが端末版になります。ほかのファイルの`import tkinter`はウィンドウ版のままで、同時に使えます。
端末版の`Tk()`は、同時に1つだけ開けます。

## ピクセルで大きさを決めているプログラム

大きさをピクセルで指定しているプログラム(`width=300`の`Frame`など)は、そのままでは1ピクセルが1文字になり、
画面に収まりません。1文字を何ピクセルとみなすかを指定すると、元に近い配置になります。

```sh
python3 -m tuitkinter --pixels 8x16 example/customers.py
```

プログラムの中では、`Tk()`より前に`tk.pixelcell(8, 16)`を呼びます。

## Pillowの画像

Pillowの`ImageTk`には対応していません。`python3 -m tuitkinter`では説明付きのエラーになりますが、`import`を置き換えた
場合、Windowsでは`master`に端末版の窓を渡すとPythonが強制終了します。JPEGなどを表示するときは、PNGに変換して
標準の`PhotoImage`に渡します。

```python
buf = io.BytesIO()
im.save(buf, "PNG")                        # im: Image.open(...)で開いた画像
photo = tk.PhotoImage(data=buf.getvalue())
```

[使い方](usage.md#環境変数)の環境変数は、Pythonからも使えます。
