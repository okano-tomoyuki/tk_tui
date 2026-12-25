# Pythonからの利用

[English](../python.md) | 日本語

Pythonのパッケージ`tuitkinter`で、既存のtkinterのプログラムを端末で動かせます。

![変更していないtkinterのプログラムを端末で動かす](../images/python.gif)

## 導入

```sh
pip install tuitkinter
```

必要なもの:

- Python 3.8以降と、標準の`tkinter`(Tcl/Tk 8.6か9。Debian/Ubuntuでは`sudo apt install python3-tk`)。
  wheelにはTcl 8.6用とTcl 9用の拡張が入っていて、`tkinter`に合う方を読み込みます。python.org版のPython(Tcl/Tk 8.6)
  のほか、HomebrewやFedoraのPython(Tcl/Tk 9)でも使えます。Tcl 9の上では、本物のTkと同じく、動いているTclと同じ
  Tkの版を名乗ります
- Linuxではxterm互換の端末。Windowsではコマンドプロンプトか Windows Terminal。macOSではターミナル.appやiTerm2など
  ([端末](usage.md#端末)を参照)

wheelはPythonの版によらず、環境ごとに1つです。

| 環境 | 配布物 |
|---|---|
| Linux x86_64、ARM64(glibc 2.17以降。今使われているほぼすべてのディストリビューション) | wheel |
| Linux 32ビットARM、armv7l(glibc 2.28以降。Raspberry Pi OS、Debian 10以降など) | wheel |
| Linux x86_64、ARM64、armv7lでmusl 1.2以降(Alpine Linux 3.13以降など) | wheel |
| Windows x64(python.org版のPython) | wheel |
| macOS 11以降、Apple Silicon | wheel |
| それ以外(MSYS2版のPythonなど) | pipがsdistからビルドする |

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

プログラムを渡さずに`python3 -m tuitkinter`を起動すると、空の窓とPythonのコンソールが開き、`tk`(tkinter)と`root`を
すぐに使えます。`--console`を付けると、動いているプログラムの中でF12でPythonのコンソールが開きます。コードは
プログラム自身の名前空間(グローバル変数)で、イベントの合間に実行し、`print`の出力はコンソールに出ます。
端末は画面の操作に使っているので、`input()`はエラーになります。

```sh
python3 -m tuitkinter                   # 空の窓とPythonのコンソール
python3 -m tuitkinter --console app.py  # 動いているapp.pyで、F12でコンソールを開け閉めする
```

`--allow-attach`を付けると、動いているプログラムに別の端末からつないで、同じようにPythonを実行できます。仕組みと
環境変数は`tuish`と同じです([別の端末からつなぐ](usage.md#別の端末からつなぐ))。つないだ側の`exit()`、`quit()`、
`detach()`、`sys.exit()`は切るだけで、プログラムは動き続けます。プログラム自身を終わらせるには`root.destroy()`を
使います。

```sh
TUITK_ATTACH_PASSWORD=secret python3 -m tuitkinter --allow-attach=demo app.py  # 一方の端末で
python3 -m tuitkinter --attach demo                                            # 別の端末で
```

![動いているtkinterのプログラムに、別の端末からつなぐ](../images/attach.gif)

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

## 画面なしでのテスト(試験的)

`tuitkinter.testing`は、tkinterのプログラムをメモリ上の画面で動かします。ディスプレイも端末も無いCIで、GUIのテストを
動かせます。unittestからもpytestからも使え、ほかのパッケージは要りません。試験的な機能で、今後の版で変わることがあります。

```python
import tkinter
from tuitkinter import testing

def test_save():
    with testing.Screen(80, 24) as screen:       # Tk()より前に始める
        app = MyApp(tkinter.Tk())                 # アプリは import tkinter のままでよい
        screen.type("hello")
        screen.press("Control-s")
        screen.click("OK")                        # 画面上の「OK」の真ん中をクリック
        screen.wait_for("Saved")                  # after()で進む処理を待つ
        assert "hello" in screen.text()
```

`Screen`の中では`import tkinter`が端末版になり、抜けると元に戻ります。先にimportしたモジュールは標準のtkinterのままなので、
アプリは`with`の中(かテストの関数の中)でimportしてください。テスト全体を`python3 -m tuitkinter -m pytest`で動かしても
かまいません。抜けるときに最初の`Tk()`の窓を閉じるので、テストごとに新しい状態から始まります。

| メソッド | すること |
|---|---|
| `text()`、`lines()` | 画面を1つの文字列で、または行のリストで返す(行末の空白は除く) |
| `find(text)` | `text`の位置`(x, y)`。無ければ`None`。幅2の文字は2桁と数える |
| `cell(x, y)` | `char`、`width`、`fg`、`bg`、`attrs`(`bold`、`underline`、`reverse`など)を持つ`Cell` |
| `type(text)` | 文字列を打つ。`\n`はReturn、`\t`はTabとして送る |
| `press(key)`、`release(key)` | キーを押す、離す。Tkのkeysymか1文字に、`Control-`、`Shift-`、`Alt-`を付けたもの |
| `click(target, button=1)` | 画面上の文字列か、位置`(x, y)`をクリックする |
| `scroll(target, delta)` | ホイールを回す。`delta`が正なら上へ |
| `resize(width, height)` | 端末の大きさを変えたときと同じく、画面の大きさを変える |
| `wait_for(text, timeout=2.0)` | `text`が現れるまでイベントを処理し、その位置を返す |
| `update()` | たまっているイベントを処理する。上のメソッドはどれも自分で行う |
| `root` | 最初の`Tk()`の窓 |

コールバック(`command`、`bind`、`after`)の中で起きた例外は、それを引き起こしたメソッドから起こし直すので、テストは
その場所で失敗します。tkinterと同じく表示するだけにするなら`raise_errors=False`を渡します。ほかに、`fullscreen=True`
(最初の窓を画面いっぱいにし、位置が窓の中身と揃う)と`taskbar=False`を指定できます。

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
