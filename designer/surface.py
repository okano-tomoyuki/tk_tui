"""編集画面。画面定義のとおりに本物のウィジェットを並べ、クリックを選択に使う。"""
import tkinter as tk
from tkinter import ttk

from fields import widget_class
from tkui import container_kind

TAG = "TkuiDesign"
CELL = 8, 16
MARK = "#ffaf00"


def _tcl(value):
    return tuple(map(_tcl, value)) if isinstance(value, list) else value


class Surface(ttk.Frame):
    """<<Select>>を送る。選ばれた場所はselectedに入る"""

    def __init__(self, master):
        super().__init__(master)
        self.canvas = tk.Canvas(self, highlightthickness=0, takefocus=0)
        xbar = ttk.Scrollbar(self, orient="horizontal", command=self.canvas.xview, takefocus=0)
        ybar = ttk.Scrollbar(self, orient="vertical", command=self.canvas.yview, takefocus=0)
        self.canvas.configure(xscrollcommand=xbar.set, yscrollcommand=ybar.set)
        self.canvas.grid(row=0, column=0, sticky="nsew")
        ybar.grid(row=0, column=1, sticky="ns")
        xbar.grid(row=1, column=0, sticky="ew")
        self.rowconfigure(0, weight=1)
        self.columnconfigure(0, weight=1)
        self.bind_class(TAG, "<Button-1>", self._press)
        for sequence, units in (("<MouseWheel>", None), ("<Button-4>", -1), ("<Button-5>", 1)):
            self.bind_class(TAG, sequence, lambda e, units=units: self.canvas.yview_scroll(
                units or (-1 if e.delta > 0 else 1), "units"))
        self.window = None
        self.widgets = {}       # 場所 → ウィジェット
        self.places = {}        # ウィジェットのパス名 → 場所
        self.variables = {}
        self.problems = []      # (場所, 説明)
        self.selected = ()
        self.marks = [tk.Frame(self.canvas, background=MARK, width=CELL[0]) for _ in range(2)]

    # ---- 組み立て --------------------------------------------------------

    def load(self, document):
        """画面を作り直す"""
        self.canvas.delete("all")
        if self.window:
            self.window.destroy()
        self.widgets, self.places, self.problems, self.variables = {}, {}, [], {}
        self.document = document
        for name, info in document.variables.items():
            cls = {"StringVar": tk.StringVar, "IntVar": tk.IntVar, "DoubleVar": tk.DoubleVar,
                   "BooleanVar": tk.BooleanVar}.get(info.get("type"))
            if cls:
                self.variables[name] = cls(self, info["value"]) if "value" in info else cls(self)
        root = document.root
        settings = root.get("window", {})
        self.window = tk.LabelFrame(self.canvas, text=settings.get("title", root["id"]))
        self._seal(self.window, ())
        widget = self._build(self.window, root, ())
        widget.pack(fill="both", expand=True)
        self._size(widget, settings)
        self.canvas.create_window(CELL[0], 0, window=self.window, anchor="nw")
        self.window.update_idletasks()
        self.canvas.configure(scrollregion=(0, 0, self.window.winfo_reqwidth() + 2 * CELL[0],
                                            self.window.winfo_reqheight() + CELL[1]))
        self.select(self.selected if self.selected in self.widgets else ())

    def _size(self, widget, settings):
        """wm geometryとminsizeの代わりに、枠の大きさを決める"""
        widget.update_idletasks()
        size = str(settings.get("geometry", "")).split("+")[0].split("-")[0].split("x")
        if len(size) == 2 and all(s.isdigit() for s in size):
            width, height = map(int, size)
        elif not self.document.root.get("children"):
            width = height = 200    # 空のウィンドウのTkの既定値
        else:
            width, height = widget.winfo_reqwidth(), widget.winfo_reqheight()
            least = settings.get("minsize")
            if not (isinstance(least, list) and len(least) == 2 and all(isinstance(v, int) for v in least)
                    and (least[0] > width or least[1] > height)):
                return
            width, height = max(width, least[0]), max(height, least[1])
        widget.configure(width=width, height=height)
        widget.pack_propagate(False)
        widget.grid_propagate(False)

    def _problem(self, where, message):
        self.problems.append((where, message))

    def _seal(self, widget, where):
        """ウィジェット自身の動作を止め、クリックを選択に使う"""
        widget.bindtags((TAG,))
        try:
            widget.configure(takefocus=0)
        except tk.TclError:
            pass
        self.places[str(widget)] = where

    def _build(self, master, node, where):
        name = node["class"]
        window = name in ("tk.Tk", "tk.Toplevel")
        if window and where:
            self._problem(where, f"{name}はルートにしか使えません")
        cls = tk.Frame if window else widget_class(name)
        if cls is None:
            self._problem(where, f"{name}は使えません")
            widget = tk.Label(master, text=f"?{name}")
        else:
            widget = cls(master)
            self._configure_options(widget, node, where, window)
        self._seal(widget, where)
        self.widgets[where] = widget
        children = node.get("children", [])
        kind = container_kind(node)
        if children and kind is None:
            self._problem(where, "子の並べ方(layout)がありません")
        for i, child in enumerate(children):
            place = where + (i,)
            self._arrange(widget, self._build(widget, child, place), kind, child.get("placement", {}), place)
        self._layout(widget, node.get("layout", {}), kind, where)
        return widget

    def _configure_options(self, widget, node, where, window):
        for option, value in node.get("options", {}).items():
            if option in ("class", "colormap", "container", "visual", "takefocus", "cursor") or window and option in (
                    "menu", "screen", "use"):
                continue        # 表示に関係しないか、作るときにしか決められない
            if isinstance(value, dict):
                if "var" not in value:
                    continue    # イベント処理は、編集中は呼ばない
                if value["var"] not in self.variables:
                    self._problem(where, f"{option}: 変数{value['var']}がありません")
                    continue
                value = self.variables[value["var"]]
            try:
                widget.configure(**{option: _tcl(value)})
            except tk.TclError as e:
                self._problem(where, f"{option}: {e}")

    def _arrange(self, parent, widget, kind, placement, where):
        placement = {k: _tcl(v) for k, v in placement.items()}
        if kind in ("notebook", "paned"):
            add, change = parent.add, lambda **kw: (parent.tab if kind == "notebook" else parent.pane)(widget, **kw)
        else:
            method = {"grid": widget.grid, "place": widget.place}.get(kind, widget.pack)
            add, change = lambda w, **kw: method(**kw), method
        try:
            add(widget, **placement)
        except tk.TclError:
            add(widget)         # 使えない項目があれば、それだけを除いて置く
            for key, value in placement.items():
                try:
                    change(**{key: value})
                except tk.TclError as e:
                    self._problem(where, f"{key}: {e}")

    def _layout(self, widget, layout, kind, where):
        try:
            if "propagate" in layout and kind in ("pack", "grid"):
                (widget.pack_propagate if kind == "pack" else widget.grid_propagate)(layout["propagate"])
            if kind == "grid":
                for key, method in (("columns", widget.columnconfigure), ("rows", widget.rowconfigure)):
                    for index, options in layout.get(key, {}).items():
                        method(int(index), **options)
        except (tk.TclError, TypeError, ValueError, AttributeError) as e:
            self._problem(where, f"layout: {e}")

    # ---- 選択 ------------------------------------------------------------

    def _press(self, event):
        where = self.places.get(str(event.widget))
        if where is None:
            return
        if isinstance(event.widget, ttk.Notebook):
            try:
                where += (event.widget.index(f"@{event.x},{event.y}"),)
            except tk.TclError:
                pass            # タブの外
        self.selected = where
        self.event_generate("<<Select>>")

    def select(self, where):
        """選んだウィジェットの両脇に印を付け、見える位置までスクロールする"""
        self.selected = where
        for i in range(1, len(where) + 1):      # 隠れているタブを前に出す
            parent = self.widgets[where[:i - 1]]
            if isinstance(parent, ttk.Notebook):
                try:
                    parent.select(self.widgets[where[:i]])
                except tk.TclError:
                    pass        # state hiddenのタブ
        self.update_idletasks()
        self.canvas.delete("mark")
        widget = self.window if where == () else self.widgets[where]
        if not widget.winfo_ismapped() and where:
            return
        x = widget.winfo_rootx() - self.window.winfo_rootx() + CELL[0]
        y = widget.winfo_rooty() - self.window.winfo_rooty()
        width, height = widget.winfo_width(), widget.winfo_height()
        for mark, at in zip(self.marks, (x - CELL[0], x + width)):
            self.canvas.create_window(at, y, window=mark, anchor="nw", width=CELL[0], height=height, tags="mark")
            mark.lift()
        self._show(self.canvas.xview, self.canvas.xview_moveto, x - CELL[0], width + 2 * CELL[0], 2)
        self._show(self.canvas.yview, self.canvas.yview_moveto, y, height, 3)

    def _show(self, view, moveto, start, length, index):
        total = float(str(self.canvas.cget("scrollregion")).split()[index])
        first, last = (v * total for v in view())
        if start < first or length > last - first:
            moveto(start / total)
        elif start + length > last:
            moveto((start + length - (last - first)) / total)
