"""画面の中のコンソールで、Pythonを評価する。

コンソールの画面はtuitkのTcl(console show)が持ち、ここは入力を評価する部分だけを渡す。
"""
import builtins
import code
import contextlib
import io
import os
import sys
import traceback

from . import _loader

_COMMAND = "::tuitk::console::PyEval"
_PACKAGE_DIR = os.path.dirname(os.path.abspath(__file__)) + os.sep


class _Interpreter(code.InteractiveInterpreter):
    def __init__(self):
        super().__init__()
        self.failed = False

    def showtraceback(self):
        self.failed = True
        exc_type, value, tb = sys.exc_info()
        # 最初の段は、ここで呼んだcode.py。tuitkinterの中の段も、使う人には関係ないので除く
        te = traceback.TracebackException(exc_type, value, tb.tb_next if tb else None)
        te.stack = traceback.StackSummary.from_list(
            [f for f in te.stack if not os.path.abspath(f.filename).startswith(_PACKAGE_DIR)])
        self.write("".join(te.format()))

    def showsyntaxerror(self, filename=None, **kwargs):
        self.failed = True
        exc_type, value, _ = sys.exc_info()
        self.write("".join(traceback.format_exception_only(exc_type, value)))


class _NoInput(io.TextIOBase):
    """評価の間の標準入力。端末は画面の操作に使っているので、読むと、止まる代わりにエラーにする。"""

    def readable(self):
        return True

    def readline(self, size=-1):
        raise RuntimeError("standard input is not available in the console (the terminal is used by the screen)")

    read = readline


class _Detach:
    """つないだ側から評価している間のexit、quit、detach。呼ぶと切る(つないだ先は動き続ける)。"""

    def __init__(self, name, called):
        self.name = name
        self.called = called   # 呼ばれたらSystemExitを入れる。プログラムが捕まえても切る

    def __repr__(self):
        return "Use %s() to detach" % self.name

    def __call__(self, code=None):
        e = SystemExit(code)
        self.called.append(e)
        raise e


_DETACH_NAMES = ("exit", "quit", "detach")


def _exit_code(e, out):
    if e.code is None:
        return 0
    if isinstance(e.code, int):
        return e.code
    print(e.code, file=out)
    return 1


def install(tk, namespace=None):
    """tkのコンソールで、Pythonを評価するようにする。

    namespace: 評価に使う辞書。Noneなら、評価のたびにそのときの__main__の辞書を使う
    (python -m tuitkinter app.py では、動いているapp.pyの名前空間になる)。
    """
    interp = _Interpreter()

    def evaluate(source):
        interp.locals = namespace if namespace is not None else sys.modules["__main__"].__dict__
        interp.failed = False
        out = io.StringIO()
        remote = tk.getvar("::tuitk::console::remote") in (1, "1", True)
        if remote and source.strip() in _DETACH_NAMES:
            return ("detach", "", 0)
        saved = {}
        called = []
        if remote:
            for name in _DETACH_NAMES:
                saved[name] = getattr(builtins, name, None)
                setattr(builtins, name, _Detach(name, called))
        stdin, sys.stdin = sys.stdin, _NoInput()
        try:
            with contextlib.redirect_stdout(out), contextlib.redirect_stderr(out):
                try:
                    more = interp.runsource(source, "<console>", "single")
                except SystemExit as e:
                    if not remote:
                        raise
                    status = _exit_code(e, out)
                    return ("detach", out.getvalue(), status)
        finally:
            sys.stdin = stdin
            for name, value in saved.items():
                if value is None:
                    delattr(builtins, name)
                else:
                    setattr(builtins, name, value)
        if called:
            status = _exit_code(called[0], out)
            return ("detach", out.getvalue(), status)
        if more:
            return ("ok", "", 1)
        return ("error" if interp.failed else "ok", out.getvalue(), 0)

    tk.createcommand(_COMMAND, evaluate)
    tk.eval("set ::tuitk::console::evaluator %s; set ::tuitk::console::language python; "
            "set ::tuitk::console::prompt {>>> }; set ::tuitk::console::prompt2 {... }" % _COMMAND)


def bind_key():
    """Tkを読み込んだら、F12でPythonのコンソールを開け閉めできるようにする(--console)。"""
    def hook(tk):
        install(tk)
        tk.call("::tuitk::console::BindKey")
    _loader.load_hooks.append(hook)


def attach_client(name):
    """別の端末で動いているプログラムにつなぐ(python -m tuitkinter --attach)。終了コードを返す。"""
    _loader.attach = None    # つなぐ側の画面はtuitkで出すが、自分は待ち受けない
    from . import Tk, TclError
    root = Tk()
    try:
        code = int(root.tk.call("::tuitk::attach::Client", name or ""))
    except TclError as e:
        root.destroy()
        print("tuitkinter: %s" % e, file=sys.stderr)
        return 1
    if code >= 0:
        root.destroy()
        return code
    root.mainloop()
    return 0


def interactive():
    """空の窓とPythonのコンソールを開いて、閉じるまで動かす(引数なしで起動したとき)。"""
    _loader.replace_tkinter()
    import tkinter
    root = tkinter.Tk()
    root.title("tuitkinter")
    namespace = {"__name__": "__console__", "tkinter": tkinter, "tk": tkinter, "root": root}
    install(root.tk, namespace)
    root.tk.call("::tuitk::console::Interactive")
    root.tk.call("console", "title", "Python %d.%d Console (tk and root are ready)" % sys.version_info[:2])
    root.mainloop()
