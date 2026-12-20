"""tkinterの画面を、ウィンドウの代わりに端末に表示する。

使い方はどちらか。呼び出し方はtkinterと同じ。

    import tktuiinter as tk             # import tkinter as tk を置き換える
    python -m tktuiinter app.py         # app.pyは無変更

1つ目は、書き換えたファイルだけが端末版を使う。ほかのファイルの ``import tkinter`` はウィンドウ版のままで、
同じプログラムの中で両方を使える。``from tktuiinter import ttk`` のようにも書ける。
2つ目は、そのプログラムの中のtkinterを、使っているライブラリの分も含めてすべて端末版にする。

インストール済みの標準のtkinterのソースを、別のモジュールとしてもう一度読み込んで作っている。
元のtkinterには手を加えない。

大きさをピクセルで決めているプログラムは、1文字を何ピクセルとみなすかを指定すると、配置が元に近くなる。

    tktuiinter.pixelcell(8, 16)                     # Tk()より前に呼ぶ
    python -m tktuiinter --pixels 8x16 app.py
"""
from . import _loader

_doc = __doc__
_loader.fill(globals())
__doc__ = _doc
