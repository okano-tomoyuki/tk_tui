"""編集画面。画面定義のとおりに本物のウィジェットを並べ、クリックを選択に使う。"""
import tkinter as tk
from tkinter import ttk

from fields import widget_class
from tkui import can_have_children, container_kind, grid_cells

TAG = "TkuiDesign"
CELL = 8, 16
MARK, TARGET = "#ffaf00", "#00afff"     # 選んだ部品と、ドラッグ先の印の色
CARRY = {       # 動かしたときに引き継ぐ置き方の項目。位置はドラッグ先で決める
    "grid": ("rowspan", "columnspan", "sticky", "padx", "pady", "ipadx", "ipady"),
    "place": ("relx", "rely", "width", "height", "relwidth", "relheight", "anchor", "bordermode"),
}


def _tcl(value):
    return tuple(map(_tcl, value)) if isinstance(value, list) else value


def _snap(distance, cell):
    """端末の1文字の倍数にそろえる"""
    return int(distance // cell) * cell


class Target:
    """ドラッグ先。indexとrowは、動かす部品を抜いた後の位置(tkui.Document.addとmoveに渡す)"""

    def __init__(self, where, rect, text, index=None, placement=None, row=None):
        self.where, self.rect, self.text = where, rect, text
        self.index, self.placement, self.row = index, placement, row


class Surface(ttk.Frame):
    """<<Select>> <<Drag>> <<Drop>> <<Open>>を送る。選ばれた場所はselected、ドラッグ先はtargetに入る"""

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
        self.bind_class(TAG, "<B1-Motion>", self._motion)
        self.bind_class(TAG, "<ButtonRelease-1>", self._release)
        self.bind_class(TAG, "<Double-Button-1>", lambda e: (self._press(e), self.event_generate("<<Open>>")))
        for sequence, units in (("<MouseWheel>", None), ("<Button-4>", -1), ("<Button-5>", 1)):
            self.bind_class(TAG, sequence, lambda e, units=units: self.canvas.yview_scroll(
                units or (-1 if e.delta > 0 else 1), "units"))
        self.window = None
        self.widgets = {}       # 場所 → ウィジェット
        self.places = {}        # ウィジェットのパス名 → 場所
        self.variables = {}
        self.problems = []      # (場所, 説明)
        self.selected = ()
        self.marks = {color: [tk.Frame(self.canvas, background=color, width=CELL[0]) for _ in range(2)]
                      for color in (MARK, TARGET)}
        self.pressed = None     # 押した位置(画面上の座標)。ドラッグできるときだけ
        self.target = None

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
        self.pressed = (event.x_root, event.y_root) if where else None
        self.target = None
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
        self.canvas.delete(MARK)
        widget = self.window if where == () else self.widgets[where]
        if not widget.winfo_ismapped() and where:
            return
        x, y, width, height = self._bracket(MARK, self._rect(widget))
        self._show(self.canvas.xview, self.canvas.xview_moveto, x - CELL[0], width + 2 * CELL[0], 2)
        self._show(self.canvas.yview, self.canvas.yview_moveto, y, height, 3)

    def _bracket(self, color, rect):
        """画面上の範囲の両脇に印を付け、canvasの座標での範囲を返す"""
        x = rect[0] - self.window.winfo_rootx() + CELL[0]
        y = rect[1] - self.window.winfo_rooty()
        self.canvas.delete(color)
        for mark, at in zip(self.marks[color], (x - CELL[0], x + rect[2])):
            self.canvas.create_window(at, y, window=mark, anchor="nw", width=CELL[0], height=rect[3], tags=color)
            mark.lift()
        return (x, y) + rect[2:]

    def _show(self, view, moveto, start, length, index):
        total = float(str(self.canvas.cget("scrollregion")).split()[index])
        first, last = (v * total for v in view())
        if start < first or length > last - first:
            moveto(start / total)
        elif start + length > last:
            moveto((start + length - (last - first)) / total)

    # ---- ドラッグ --------------------------------------------------------

    @staticmethod
    def _rect(widget):
        return widget.winfo_rootx(), widget.winfo_rooty(), widget.winfo_width(), widget.winfo_height()

    def contains(self, x, y):
        left, top, width, height = self._rect(self.canvas)
        return left <= x < left + width and top <= y < top + height

    def _motion(self, event):
        x, y = event.x_root, event.y_root
        if not self.pressed or self.target is None and (x, y) == self.pressed:
            return
        self.drag(x, y, self.selected)

    def _release(self, event):
        self.pressed = None
        if self.target:
            self.event_generate("<<Drop>>")
            self.end_drag()

    def drag(self, x, y, moving=None):
        """ドラッグ中の位置を伝える。movingは動かす部品の場所(新しい部品ならNone)"""
        self.target = self.find_target(x, y, moving) if self.contains(x, y) else None
        if self.target:
            self._bracket(TARGET, self.target.rect)
        else:
            self.canvas.delete(TARGET)
        self.event_generate("<<Drag>>")

    def end_drag(self):
        self.target = self.pressed = None
        self.canvas.delete(TARGET)

    def find_target(self, x, y, moving=None):
        """画面上の位置に落としたときの、親と置き方を決める"""
        where = ()          # 指している所の、一番内側の入れ物。どこでもなければルート
        for place, node in self.document.walk():
            left, top, width, height = self._rect(self.widgets[place])
            if (can_have_children(node) and self.widgets[place].winfo_viewable() and left <= x < left + width
                    and top <= y < top + height and (moving is None or place[:len(moving)] != moving)):
                where = place
        node, widget = self.document.node(where), self.widgets[where]
        kind = container_kind(node) or "grid"
        same = moving is not None and moving[:-1] == where
        others = [(i, child) for i, child in enumerate(node.get("children", [])) if not (same and i == moving[-1])]
        old = self.document.node(moving).get("placement", {}) if moving else {}
        carried = {k: old[k] for k in CARRY.get(kind, ()) if k in old}
        if kind == "grid":
            return self._grid_target(where, node, widget, x, y, moving if same else None, others, carried, old)
        if kind == "place":
            return self._place_target(where, widget, x, y, moving, same, carried, old)
        if kind == "pack":
            return self._pack_target(where, node, widget, x, y, moving if same else None, others)
        return Target(where, self._rect(widget), f"{node['id']}の最後")

    def _grid_target(self, where, node, widget, x, y, moving, others, carried, old):
        """空いているマスならそこへ、部品があるマスなら行を挿入する"""
        column, row = (max(v, 0) for v in widget.grid_location(x - widget.winfo_rootx(), y - widget.winfo_rooty()))
        cells = grid_cells(node.get("children", []))
        hit = next((i for i, _ in others if cells[i][0] <= row < cells[i][0] + cells[i][2]
                    and cells[i][1] <= column < cells[i][1] + cells[i][3]), None)
        if hit is None:
            box = widget.grid_bbox(column, row)
            rect = (widget.winfo_rootx() + box[0], widget.winfo_rooty() + box[1],
                    max(box[2], CELL[0]), max(box[3], CELL[1])) if box[2] and box[3] else (x, y) + CELL
            return Target(where, rect, f"{node['id']}の{row}行{column}列", placement={**carried, "row": row, "column": column})
        below = moving is not None and cells[moving[-1]][0] < cells[hit][0]     # 下へ動かすときは、その部品の下
        row = cells[hit][0] + (cells[hit][2] if below else 0)
        name = node["children"][hit]["id"]
        return Target(where, self._rect(self.widgets[where + (hit,)]), f"{name}の{'下' if below else '上'}({node['id']}に行を挿入)",
                      placement={**carried, "row": row, "column": column}, row=row)

    def _place_target(self, where, widget, x, y, moving, same, carried, old):
        name = self.document.node(where)["id"]
        if same and self.pressed:           # 動いた分だけずらす
            left, top, width, height = self._rect(self.widgets[moving])
            dx, dy = (_snap(a - b, cell) for a, b, cell in zip((x, y), self.pressed, CELL))
            at = {"x": round(old.get("x", 0) + dx), "y": round(old.get("y", 0) + dy)}
            return Target(where, (left + dx, top + dy, width, height), f"{name}の x={at['x']} y={at['y']}",
                          placement={**carried, **at})
        probe = tk.Frame(widget)            # 枠の内側の原点を調べる
        probe.place(x=0, y=0)
        probe.update_idletasks()
        at = {"x": max(0, _snap(x - probe.winfo_rootx(), CELL[0])), "y": max(0, _snap(y - probe.winfo_rooty(), CELL[1]))}
        probe.destroy()
        return Target(where, (x, y) + CELL, f"{name}の x={at['x']} y={at['y']}", placement=at)

    def _pack_target(self, where, node, widget, x, y, moving, others):
        """兄弟の並びの中の位置。指した部品の手前(後ろへ動かすときは後ろ)に入れる"""
        index, hit = 0, None
        for i, child in others:
            left, top, width, height = self._rect(self.widgets[where + (i,)])
            side = child.get("placement", {}).get("side", "top")
            at, start, length = (x, left, width) if side in ("left", "right") else (y, top, height)
            if start <= at < start + length and left <= x < left + width:
                hit = i
                after = moving is not None and moving[-1] < i
            else:
                after = at < start if side in ("right", "bottom") else at >= start + length
            index += after
        if hit is None:
            return Target(where, self._rect(widget), f"{node['id']}の{index + 1}番目", index=index)
        after = moving is not None and moving[-1] < hit
        return Target(where, self._rect(self.widgets[where + (hit,)]),
                      f"{node['children'][hit]['id']}の{'後' if after else '前'}({node['id']})", index=index)
