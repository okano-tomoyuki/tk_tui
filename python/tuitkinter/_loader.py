"""標準のtkinterのソースから、端末版のモジュールを作る。

標準の_tkinterは、Tkを初期化せず、Tclだけで起動できる。そこへTclのloadコマンドでtuitkを読み込む。
"""
import atexit
import builtins
import ctypes
import importlib
import importlib.abc
import importlib.machinery
import importlib.util
import os
import sys
import types

from ._output import Held

try:
    import _tkinter
except ImportError as e:
    raise ImportError("tuitkinter needs the standard tkinter (Debian/Ubuntu: apt install python3-tk): %s" % e,
                      name="_tkinter") from e

PACKAGE = __name__.rpartition(".")[0]
# Tclの拡張は、作ったときのTclの主版(8か9)でしか読み込めない(スタブの形が違う)。wheelには両方が入っているので、
# _tkinterが使うTclに合う方を選ぶ。Tcl 9用は名前に9を付ける(tuitk9.dll、libtuitk9.so)。
_SUFFIX = "9" if int(_tkinter.TCL_VERSION.split(".")[0]) >= 9 else ""
LIBRARY = os.path.join(os.path.dirname(os.path.abspath(__file__)),
                       ("tuitk%s.dll" if os.name == "nt" else "libtuitk%s.so") % _SUFFIX)
SUBMODULES = ("constants", "font", "ttk", "messagebox", "simpledialog", "filedialog", "colorchooser",
              "commondialog", "dialog", "scrolledtext", "dnd")
_QUIT = "_tuitkinter_quit"

_original = importlib.util.find_spec("tkinter")
if _original is None:
    raise ImportError("tuitkinter needs the standard tkinter (Debian/Ubuntu: apt install python3-tk)", name="tkinter")
if not os.path.exists(LIBRARY):
    raise ImportError("%s is missing (this tuitkinter was built without Tcl %s support)"
                      % (LIBRARY, _tkinter.TCL_VERSION))
_lib = ctypes.CDLL(LIBRARY)


# ------------------------------------------------ _tkinterの代わりに見せるもの

def _create(screenName=None, baseName="", className="Tk", interactive=False, wantobjects=True,
            wantTk=True, sync=False, use=None):
    tk = _tkinter.create(None, baseName, className, interactive, wantobjects, False, False, None)
    if wantTk:
        _load_tk(tk)
    return tk


_cell = (1, 1)


def pixelcell(width=None, height=None):
    """1文字を何ピクセルとみなすかを設定する。Tk()より前に呼ぶ。引数が無ければ、今の値を返す。

    ピクセルで大きさを決めているプログラムのためのもの。pixelcell(8, 16) とすると、width=200 の Frame は
    200文字でなく25文字分の幅になり、winfo_width() や event.x などもピクセルで返る。既定は (1, 1) で、換算しない。
    """
    global _cell
    if width is None and height is None:
        return _cell
    width, height = int(width), int(height)
    if not (1 <= width <= 1000 and 1 <= height <= 1000):
        raise ValueError("cell size must be between 1 and 1000")
    if _lib.Tuitk_GetNumMainWindows():
        raise RuntimeError("pixelcell() must be called before Tk()")
    _cell = (width, height)


# python -m tuitkinter --root で指定した、最初の窓の状態(normal、zoomed、fullscreen)。Noneなら環境変数TUITK_ROOTに従う
root_state = None
load_hooks = []     # Tkを読み込むたびに、Tclのインタプリタを渡して呼ぶ(testingが使う)
# 別の端末からつなげるようにするか(--allow-attach、環境変数TUITK_ATTACH)。onか名前。Noneならしない
attach = os.environ.get("TUITK_ATTACH") or None


def _load_tk(tk):
    tk.call("load", LIBRARY, "Tuitk")
    tk.call("tuitk::pixelcell", *_cell)
    if root_state == "fullscreen":
        tk.call("wm", "attributes", ".", "-fullscreen", 1)
    elif root_state:
        tk.call("wm", "attributes", ".", "-fullscreen", 0)
        tk.call("wm", "state", ".", root_state)
    # _tkinterのmainloopは、本物のTkの窓が無くなると終わる。tuitkの窓は数えないので、自分で終わらせる。
    tk.createcommand(_QUIT, lambda *args: _loops and tk.quit())
    tk.call("trace", "add", "command", ".", "delete", _QUIT)
    for hook in list(load_hooks):
        hook(tk)
    if attach:
        _start_attach(tk)


def _start_attach(tk):
    """最初のTkで、別の端末からつなげるようにする。評価はPythonで、__main__の名前空間で行う。"""
    global attach
    from . import _console
    name, attach = attach, None   # 2つ目のTk()では待ち受けない
    password = os.environ.get("TUITK_ATTACH_PASSWORD", "")
    path = os.environ.get("TUITK_ATTACH_PASSWORD_FILE", "")
    if not password and path:
        with open(path, encoding="utf-8") as f:
            password = f.readline().rstrip("\r\n")
    _console.install(tk)
    tk.call("::tuitk::attach::Start", name, os.environ.get("TUITK_ATTACH_AUTH", ""), password)


_shim = types.ModuleType("_tkinter", _tkinter.__doc__)
_shim.__dict__.update({k: v for k, v in vars(_tkinter).items() if not k.startswith("__")})
_shim.create = _create

_loops = 0


def _has_window(tk):
    return bool(tk.call("info", "commands", "."))


def _mainloop(tk):
    global _loops
    if not _has_window(tk):
        return
    _loops += 1
    try:
        tk.mainloop(-1)
    finally:
        _loops -= 1
        # 入れ子のときは、窓が無くなったことを外側にも伝える。
        if _loops and not _has_window(tk):
            tk.quit()


# ------------------------------------------------------ ソースの読み込み

def _import(name, globals=None, locals=None, fromlist=(), level=0):
    """端末版のモジュールの中で使うimport。tkinterを端末版に読み替える。"""
    if level == 0:
        if name == "_tkinter":
            return _shim
        if name == "tkinter" or name.startswith("tkinter."):
            name = PACKAGE + name[len("tkinter"):]
    return builtins.__import__(name, globals, locals, fromlist, level)


_builtins = dict(vars(builtins), __import__=_import)


class _Loader(importlib.abc.Loader):
    def __init__(self, spec):
        self._spec = spec

    def create_module(self, spec):
        return None

    def exec_module(self, module):
        module.__dict__["__builtins__"] = _builtins
        exec(self._spec.loader.get_code(self._spec.name), module.__dict__)

    def get_source(self, fullname):
        return self._spec.loader.get_source(self._spec.name)


class _Finder(importlib.abc.MetaPathFinder):
    """tuitkinter.ttk などを、tkinterのttk.pyなどから作る。"""

    def find_spec(self, fullname, path=None, target=None):
        parent, _, name = fullname.rpartition(".")
        if parent != PACKAGE or name not in SUBMODULES:
            return None
        spec = importlib.machinery.PathFinder.find_spec("tkinter." + name, _original.submodule_search_locations)
        if spec is None:
            return None
        return importlib.util.spec_from_file_location(fullname, spec.origin, loader=_Loader(spec))


def fill(namespace):
    """tuitkinterの中身を作る。"""
    sys.meta_path.append(_Finder())
    namespace["__builtins__"] = _builtins
    exec(_original.loader.get_code("tkinter"), namespace)

    Tk = namespace["Tk"]
    get_default_root = namespace["_get_default_root"]

    def mainloop(n=0):
        """Run the main loop of Tcl."""
        _mainloop(get_default_root("run the main loop").tk)

    def misc_mainloop(self, n=0):
        """Call the mainloop of Tk."""
        _mainloop(self.tk)

    def loadtk(self):
        if not self._tkloaded:
            _load_tk(self.tk)
            self._loadtk()

    original_report = Tk.report_callback_exception

    def report_callback_exception(self, exc, val, tb):
        """標準エラー出力に書くだけでは気づけないので、画面でも知らせる。"""
        original_report(self, exc, val, tb)
        if _lib.Tuitk_ScreenIsOpen():
            import traceback
            try:
                self.tk.call("set", "errorInfo", "".join(traceback.format_exception(exc, val, tb)))
                self.tk.call("after", "idle", ("bgerror", "%s: %s" % (exc.__name__, val)))
            except _tkinter.TclError:
                pass

    namespace["pixelcell"] = pixelcell
    namespace["mainloop"] = mainloop
    namespace["Misc"].mainloop = misc_mainloop
    Tk.loadtk = loadtk
    Tk.report_callback_exception = report_callback_exception
    _install_output()


def replace_tkinter():
    """このプロセスのtkinterを、すべて端末版にする(python -m tuitkinter のとき)。"""
    sys.modules["tkinter"] = sys.modules[PACKAGE]
    for name in SUBMODULES:
        try:
            sys.modules["tkinter." + name] = importlib.import_module(PACKAGE + "." + name)
        except ModuleNotFoundError:
            pass


# ---------------------------------------------------------- 出力と終了

def _shutdown():
    """端末を元に戻し、ためておいた出力を書く。"""
    _lib.Tuitk_Shutdown()
    for s in (sys.stdout, sys.stderr):
        if isinstance(s, Held):
            s.flush()


def _install_output():
    for name in ("stdout", "stderr"):
        stream = getattr(sys, name)
        if stream is not None and stream.isatty():
            setattr(sys, name, Held(stream, _lib.Tuitk_ScreenIsOpen))
    atexit.register(_shutdown)

    # 捕まえられなかった例外は、端末を戻してから表示する。
    previous = sys.excepthook

    def excepthook(*args):
        _shutdown()
        previous(*args)

    sys.excepthook = excepthook
