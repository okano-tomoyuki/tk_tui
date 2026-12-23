"""画面を使わずに、tkinterのプログラムをテストする(試験的。今後の版で変わることがある)。

    from tuitkinter import testing

    with testing.Screen(80, 24) as screen:      # Tk()より前に始める
        app = MyApp(tkinter.Tk())               # アプリはimport tkinterのままでよい
        screen.type("hello")
        screen.press("Control-s")
        screen.click("OK")
        assert "Saved" in screen.text()

Screenの中では、tkinterの描画先が端末でなく、メモリ上の画面になる。操作するたびにイベントを処理するので、
text()はいつも最新の画面を返す。コールバックの中で起きた例外は、その操作を呼んだところで起こし直す。
"""
import collections
import os
import sys
import time

from . import _loader

__all__ = ["Screen", "Cell"]

Cell = collections.namedtuple("Cell", "char width fg bg attrs")
Cell.__doc__ = """画面の1文字分。fgとbgは"#rrggbb"か"default"。attrsはbold、dim、underline、reverse、italicのうち付いているもの。
幅2の文字の右半分は、widthが0になる。"""

_MODIFIERS = {"Control": "Control", "Shift": "Shift", "Alt": "Alt", "Meta": "Alt", "Option": "Alt"}


class Screen:
    """メモリ上の画面。withで使うか、start()とclose()を呼ぶ。

    width、height: 画面の大きさ(文字数)。
    fullscreen: 最初の窓を画面いっぱいに広げ、題名の行を出さない。座標が窓の中の位置と揃う。
    taskbar: 画面の下にタスクバーを出す。
    replace_tkinter: Screenの中では、import tkinterを端末版にする。抜けると元に戻す。
        python -m tuitkinter -m pytest のように、すでに差し替わっているときは何もしない。
    raise_errors: コールバックの中で起きた例外を、操作を呼んだところで起こす。偽なら標準エラー出力に書くだけ。
    """

    def __init__(self, width=80, height=24, *, fullscreen=True, taskbar=False, replace_tkinter=True,
                 raise_errors=True):
        self.size = (int(width), int(height))
        self._fullscreen = fullscreen
        self._taskbar = taskbar
        self._replace = replace_tkinter
        self._raise = raise_errors
        self._started = False
        self._errors = []
        self._saved_modules = None

    # ------------------------------------------------------------ 始めと終わり

    def __enter__(self):
        self.start()
        return self

    def __exit__(self, exc_type, exc, tb):
        self.close(check=exc_type is None)
        return False

    def start(self):
        """画面を用意する。Tk()を作る前に呼ぶ。"""
        if self._started:
            raise RuntimeError("the screen is already started")
        if _loader._lib.Tuitk_SetBackend(b"headless") != 0:
            raise RuntimeError("tuitk is already showing a screen: destroy the other Tk windows first")
        module = sys.modules[_loader.PACKAGE]
        self._tk_class = module.Tk
        self._saved_report = module.Tk.__dict__.get("report_callback_exception")
        self._saved_state = _loader.root_state
        if self._raise:
            errors = self._errors

            def report_callback_exception(root, exc, val, tb):
                errors.append(val.with_traceback(tb))

            module.Tk.report_callback_exception = report_callback_exception
        _loader.root_state = "fullscreen" if self._fullscreen else "normal"
        _loader.load_hooks.append(self._on_load)
        if self._replace and sys.modules.get("tkinter") is not module:
            names = ["tkinter"] + ["tkinter." + name for name in _loader.SUBMODULES]
            self._saved_modules = {name: sys.modules.get(name) for name in names}
            _loader.replace_tkinter()
        self._started = True

    def close(self, check=True):
        """最初の窓を閉じ、tkinterを元に戻す。checkが真なら、報告していないコールバックの例外を起こす。"""
        if not self._started:
            return
        self._started = False
        module = sys.modules[_loader.PACKAGE]
        try:
            root = module._default_root
            if root is not None:
                try:
                    # 残っているafterは、窓を閉じた後に動いて、消えたコマンドを呼んでしまうので取り消す
                    for after in root.tk.splitlist(root.tk.call("after", "info")):
                        root.tk.call("after", "cancel", after)
                    root.destroy()
                except Exception:
                    pass
        finally:
            _loader.load_hooks.remove(self._on_load)
            _loader.root_state = self._saved_state
            if self._saved_report is not None:
                self._tk_class.report_callback_exception = self._saved_report
            elif "report_callback_exception" in self._tk_class.__dict__:
                del self._tk_class.report_callback_exception
            if self._saved_modules is not None:
                for name, value in self._saved_modules.items():
                    if value is None:
                        sys.modules.pop(name, None)
                    else:
                        sys.modules[name] = value
                self._saved_modules = None
            default = os.environ.get("TUITK_BACKEND") or ("console" if os.name == "nt" else "ansi")
            _loader._lib.Tuitk_SetBackend(default.encode())
        if check:
            self._check()

    def _on_load(self, tk):
        if not self._taskbar:
            tk.call("tuitk::taskbar", "off")
        tk.call("tuitk::inject", "resize", *self.size)

    # ------------------------------------------------------------ 内部

    @property
    def root(self):
        """テストしている最初の窓(tkinter.Tk)。"""
        if not self._started:
            raise RuntimeError("the screen is not started")
        root = sys.modules[_loader.PACKAGE]._default_root
        if root is None:
            raise RuntimeError("no Tk window yet: create tkinter.Tk() first")
        return root

    def _call(self, *args):
        return self.root.tk.call(*args)

    def _check(self):
        if self._errors:
            error = self._errors[0]
            del self._errors[:]
            raise error

    def update(self):
        """たまっているイベントを処理して、画面を最新にする。"""
        self.root.update()
        self._check()

    def _inject(self, *args):
        self._call("tuitk::inject", *args)
        self.update()

    # ------------------------------------------------------------ 読む

    def lines(self):
        """画面の各行の文字列(行末の空白は除く)。"""
        self.update()
        return [line.rstrip() for line in self.root.tk.splitlist(self._call("tuitk::screen"))]

    def text(self):
        """画面全体を1つの文字列にしたもの。末尾の空の行は除く。"""
        return "\n".join(self.lines()).rstrip("\n")

    def __str__(self):
        return self.text()

    def cell(self, x, y):
        """(x, y)の1文字分をCellで返す。xとyは0から数える文字の位置。"""
        self.update()
        return self._cell(x, y)

    def _cell(self, x, y):
        tk = self.root.tk
        d = dict(zip(*[iter(tk.splitlist(tk.call("tuitk::cell", x, y)))] * 2))
        return Cell(str(d["char"]), int(d["width"]), str(d["fg"]), str(d["bg"]),
                    tuple(str(a) for a in tk.splitlist(d["attrs"])))

    def find(self, text):
        """textが最初に現れる位置(x, y)。見つからなければNone。幅2の文字は2桁と数える。"""
        if not text:
            raise ValueError("text must not be empty")
        width = self.size[0]
        for y, line in enumerate(self.lines()):
            if text not in line:
                continue
            columns, chars = [], []
            for x in range(width):
                c = self._cell(x, y)
                if c.width:
                    columns.append(x)
                    chars.append(c.char)
            i = "".join(chars).find(text)
            if i >= 0:
                # 結合文字は前の文字と同じ桁にまとめているので、文字の並びから桁へ戻す
                offset = 0
                for k, ch in enumerate(chars):
                    if offset == i:
                        return columns[k], y
                    offset += len(ch)
        return None

    def _locate(self, target):
        if isinstance(target, str):
            at = self.find(target)
            if at is None:
                raise AssertionError("%r is not on the screen:\n%s" % (target, self.text()))
            # 文字列の真ん中を指す
            x, y = at
            return x + (len(target) - 1) // 2, y
        x, y = target
        return int(x), int(y)

    def wait_for(self, text, timeout=2.0):
        """textが画面に現れるまでイベントを処理しながら待ち、位置(x, y)を返す。現れなければAssertionError。"""
        deadline = time.monotonic() + timeout
        while True:
            at = self.find(text)
            if at is not None:
                return at
            if time.monotonic() >= deadline:
                raise AssertionError("%r did not appear within %gs:\n%s" % (text, timeout, self.text()))
            time.sleep(0.01)

    # ------------------------------------------------------------ 操作

    @staticmethod
    def _parse_key(key):
        if key == "-":
            mods, sym = [], "-"
        elif key.endswith("--"):
            *mods, sym = key[:-2].split("-") + ["-"]     # "Control--" はCtrlとマイナスのキー
        else:
            *mods, sym = key.split("-")
        unknown = [m for m in mods if m not in _MODIFIERS]
        if unknown or not sym:
            raise ValueError("bad key %r: use a Tk keysym with Control-, Shift- or Alt-" % key)
        return sym, " ".join(_MODIFIERS[m] for m in mods)

    def press(self, key):
        """キーを押す。keyはTkのkeysymか1文字に、修飾キーを付けたもの("Return"、"a"、"Control-s"、"Alt-f")。"""
        sym, mods = self._parse_key(key)
        self._inject("key", sym, mods)

    def release(self, key):
        """キーを離す(<KeyRelease>を送る)。書き方はpress()と同じ。"""
        sym, mods = self._parse_key(key)
        self._inject("keyup", sym, mods)

    def type(self, text):
        """文字列を1文字ずつ打つ。改行はReturn、タブはTabとして送る。"""
        for ch in text:
            self._inject("key", {"\n": "Return", "\t": "Tab"}.get(ch, ch))

    def click(self, target, button=1):
        """targetをクリックする。targetは画面上の文字列(その真ん中を押す)か、位置(x, y)。"""
        x, y = self._locate(target)
        self._inject("press", button, x, y)
        self._inject("release", button, x, y)

    def scroll(self, target, delta):
        """targetの上でホイールを回す。deltaが正なら上へ、負なら下へ。"""
        x, y = self._locate(target)
        self._inject("wheel", 120 if delta > 0 else -120, x, y)

    def resize(self, width, height):
        """画面の大きさを変える。端末の大きさを変えたときと同じく、窓が並べ直される。"""
        self.size = (int(width), int(height))
        self._inject("resize", *self.size)
