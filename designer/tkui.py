"""画面定義(*.tkui.json)の読み書き。形式はtk-designerのdocs/dsl-spec.md(formatVersion 1)に従う。"""
import copy
import json
import re
from decimal import Decimal

FORMAT_VERSION = 1

# オブジェクトのキーの順(tk-designerのserialize.tsと同じ)。ここに無いキーは末尾に辞書順で並べる
KEY_ORDER = {key: i for i, key in enumerate("""
    $schema formatVersion variables root
    id class window options layout placement bindings children
    title geometry resizable minsize maxsize
    manager propagate columns rows
    side fill expand row column rowspan columnspan sticky x y relx rely width height relwidth relheight
    anchor bordermode padx pady ipadx ipady text underline padding state
    type value weight pad uniform sequence handler
    """.split())}
NAME_KEYED = {"variables", "options", "columns", "rows"}    # キーが利用者の決めた名前のもの。名前の順に並べる


# 子の並べ方をlayoutで決めるクラス
LAYOUT_CLASSES = {"tk.Tk", "tk.Toplevel", "tk.Frame", "tk.LabelFrame", "ttk.Frame", "ttk.Labelframe"}
WITH_TEXT = {"tk.LabelFrame", "ttk.Labelframe", "ttk.Button", "ttk.Label", "ttk.Checkbutton", "ttk.Radiobutton"}


class TkuiError(Exception):
    pass


def _collate(name, numeric):
    """JavaScriptのlocaleCompare(..., "en")と同じ順になるキー。numericなら数字の並びを数として比べる"""
    parts = re.findall(r"\d+|." if numeric else r".", name, re.S)
    return ([(1, int(p), "") if p.isdigit() else (2, 0, p.lower()) if p.isalpha() else (0, 0, p) for p in parts],
            [p.isupper() for p in parts])


def _scalar(value):
    if isinstance(value, float):
        if value.is_integer() and abs(value) < 1e21:
            return str(int(value))
        if 1e-6 <= abs(value) < 1e-4:       # JavaScriptは0.000001までを小数で書く
            return format(Decimal(repr(value)), "f")
        return re.sub(r"e([+-])0+", r"e\1", repr(value))
    return json.dumps(value, ensure_ascii=False)


def _write(value, indent, parent):
    inner = indent + "  "
    if isinstance(value, list):
        if not any(isinstance(v, (list, dict)) for v in value):
            return "[" + ", ".join(map(_scalar, value)) + "]"
        return "[\n" + ",\n".join(inner + _write(v, inner, None) for v in value) + "\n" + indent + "]"
    if isinstance(value, dict):
        if not value:
            return "{}"
        if parent in NAME_KEYED:
            keys = sorted(value, key=lambda k: _collate(k, True))
        else:
            keys = sorted(value, key=lambda k: (KEY_ORDER.get(k, len(KEY_ORDER)), _collate(k, False)))
        return "{\n" + ",\n".join(f"{inner}{_scalar(k)}: {_write(value[k], inner, k)}" for k in keys) + "\n" + indent + "}"
    return _scalar(value)


def serialize(data):
    """正規形のテキストにする。同じ内容なら常に同じテキストになる"""
    return _write(data, "", None) + "\n"


def container_kind(node):
    """子の置き方: pack grid place notebook paned。決まっていなければNone"""
    if node["class"] == "ttk.Notebook":
        return "notebook"
    if node["class"] == "ttk.PanedWindow":
        return "paned"
    kind = node.get("layout", {}).get("manager")
    return kind if kind in ("pack", "grid", "place") else None


def can_have_children(node):
    return node["class"] in LAYOUT_CLASSES or container_kind(node) in ("notebook", "paned")


def signature(class_name):
    """commandの引数の形"""
    return "value" if class_name == "ttk.Scale" else "none"


def _span(placement, name):
    value = placement.get(name, 1)
    return value if isinstance(value, int) else 1


def grid_cells(children):
    """gridの子ごとの(row, column, rowspan, columnspan)。rowが無ければ、Tkと同じく今までの行の次に置く"""
    cells, end = [], 0
    for child in children:
        placement = child.get("placement", {})
        row = placement.get("row", end)
        column = placement.get("column", 0)
        cell = (row if isinstance(row, int) else end, column if isinstance(column, int) else 0,
                _span(placement, "rowspan"), _span(placement, "columnspan"))
        cells.append(cell)
        end = max(end, cell[0] + cell[2])
    return cells


def default_placement(kind, siblings, name):
    if kind == "grid":
        return {"row": max([row + span for row, _, span, _ in grid_cells(siblings)], default=0), "column": 0}
    return {"place": {"x": 0, "y": 0}, "notebook": {"text": name}}.get(kind)


def _check(node, where):
    if not isinstance(node, dict) or not isinstance(node.get("id"), str) or not isinstance(node.get("class"), str):
        raise TkuiError(f"{where}: idとclassが必要です")
    for key, kind, name in (("window", dict, "オブジェクト"), ("options", dict, "オブジェクト"),
                            ("layout", dict, "オブジェクト"), ("placement", dict, "オブジェクト"),
                            ("bindings", list, "配列"), ("children", list, "配列")):
        if not isinstance(node.get(key, kind()), kind):
            raise TkuiError(f"{where}.{key}: {name}ではありません")
    for i, child in enumerate(node.get("children", [])):
        _check(child, f"{where}.children[{i}]")


class Document:
    """1つの画面。ノードの場所は、ルートからの子の番号の組で表す(ルートは空の組)"""

    def __init__(self, path):
        self.path = path
        self.text = self._read()
        try:
            data = json.loads(self.text)
        except ValueError as e:
            raise TkuiError(f"JSONとして読めません: {e}") from None
        if not isinstance(data, dict):
            raise TkuiError("画面定義ではありません")
        if type(data.get("formatVersion")) is not int or data["formatVersion"] != FORMAT_VERSION:
            raise TkuiError(f"formatVersion {data.get('formatVersion')} には対応していません(対応: {FORMAT_VERSION})")
        _check(data.get("root"), "root")
        variables = data.get("variables", {})
        if not isinstance(variables, dict) or not all(isinstance(v, dict) for v in variables.values()):
            raise TkuiError("variables: オブジェクトではありません")
        self.data = data
        self._saved = copy.deepcopy(data)
        self.where = ()                     # 画面で選んでいる場所
        self._undo, self._redo = [], []     # (dataの控え, そのとき選んでいた場所)

    def _read(self):
        try:
            with open(self.path, encoding="utf-8-sig", newline="") as f:
                return f.read()
        except (OSError, UnicodeDecodeError) as e:
            raise TkuiError(str(e)) from None

    @property
    def root(self):
        return self.data["root"]

    @property
    def variables(self):
        return self.data.get("variables", {})

    @property
    def dirty(self):
        return serialize(self.data) != serialize(self._saved)

    def changed_on_disk(self):
        """開いた後(または保存した後)に、ほかのプログラムが書き換えたか"""
        try:
            return self._read() != self.text
        except TkuiError:
            return True

    def save(self):
        text = serialize(self.data)
        if "\r\n" in self.text:
            text = text.replace("\n", "\r\n")
        try:
            with open(self.path, "w", encoding="utf-8", newline="") as f:
                f.write(text)
        except OSError as e:
            raise TkuiError(str(e)) from None
        self.text = text
        self._saved = copy.deepcopy(self.data)

    def node(self, where):
        node = self.root
        for i in where:
            node = node["children"][i]
        return node

    def parent(self, where):
        return self.node(where[:-1]) if where else None

    def walk(self):
        def visit(node, where):
            yield where, node
            for i, child in enumerate(node.get("children", [])):
                yield from visit(child, where + (i,))
        return visit(self.root, ())

    def names(self):
        """使われている名前。ウィジェット、変数、イベント処理は同じ名前を使えない"""
        for name in self.variables:
            yield name
        for _, node in self.walk():
            yield node["id"]
            for value in node.get("options", {}).values():
                if isinstance(value, dict) and "handler" in value:
                    yield value["handler"]
            for binding in node.get("bindings", []):
                if isinstance(binding, dict) and "handler" in binding:
                    yield binding["handler"]

    # ---- 変更。どれも、元に戻す操作の1回分になる --------------------------

    def _begin(self):
        self._undo.append((copy.deepcopy(self.data), self.where))
        self._redo.clear()

    def _swap(self, source, other):
        if not source:
            return None
        other.append((self.data, self.where))
        self.data, where = source.pop()
        return where

    def undo(self):
        """元に戻し、そのとき選んでいた場所を返す。戻すものが無ければNone"""
        return self._swap(self._undo, self._redo)

    def redo(self):
        return self._swap(self._redo, self._undo)

    # 変数とイベント

    def sorted_variables(self):
        return sorted(self.variables, key=lambda name: _collate(name, True))

    def references(self, name):
        """変数を使っている(場所, オプション名)"""
        return [(where, option) for where, node in self.walk() for option, value in node.get("options", {}).items()
                if value == {"var": name}]

    def handlers(self):
        """イベント処理の名前 → 引数の形(none value event)"""
        found = {}
        for _, node in self.walk():
            for value in node.get("options", {}).values():
                if isinstance(value, dict) and "handler" in value:
                    found.setdefault(value["handler"], signature(node["class"]))
            for binding in node.get("bindings", []):
                if isinstance(binding, dict) and "handler" in binding:
                    found.setdefault(binding["handler"], "event")
        return found

    def _free_name(self, base, separator=""):
        used, name, n = set(self.names()), base, 1
        while name in used:
            n += 1
            name = f"{base}{separator}{n}"
        return name

    def handler_name(self, where, sequence=None):
        """イベント処理の名前の案。commandはon_<id>、bindはon_<id>_<イベント>"""
        name = "on_" + self.node(where)["id"]
        if sequence:
            words = re.sub(r"([a-z0-9])([A-Z])", r"\1_\2", sequence)
            name += "_" + re.sub(r"[^A-Za-z0-9]+", "_", words).strip("_").lower()
        return self._free_name(name, "_")

    def add_binding(self, where, sequence):
        """イベントを足し、その番号を返す"""
        handler = self.handler_name(where, sequence)
        self._begin()
        bindings = self.node(where).setdefault("bindings", [])
        bindings.append({"sequence": sequence, "handler": handler})
        return len(bindings) - 1

    def set_binding(self, where, index, handler):
        """イベント処理の名前を変える。Noneならイベントごと消す"""
        self._begin()
        node = self.node(where)
        if handler is None:
            del node["bindings"][index]
            if not node["bindings"]:
                del node["bindings"]
        else:
            node["bindings"][index]["handler"] = handler

    def add_variable(self, kind, use=None):
        """変数を足し、名前を返す。useに(場所, オプション名)を渡すと、そこから使う"""
        base = {"StringVar": "text_var", "IntVar": "int_var", "DoubleVar": "double_var", "BooleanVar": "bool_var"}[kind]
        if use:
            base = f"{self.node(use[0])['id']}_{re.sub('variable$', '', use[1]) or 'value'}"
        name = self._free_name(base)
        self._begin()
        self.data.setdefault("variables", {})[name] = {"type": kind}
        if use:
            self.node(use[0]).setdefault("options", {})[use[1]] = {"var": name}
        return name

    def remove_variable(self, name):
        """変数と、それを使っているオプションを消す"""
        self._begin()
        for where, option in self.references(name):
            node = self.node(where)
            del node["options"][option]
            if not node["options"]:
                del node["options"]
        del self.data["variables"][name]
        if not self.data["variables"]:
            del self.data["variables"]

    def rename_variable(self, name, new):
        self._begin()
        for where, option in self.references(name):
            self.node(where)["options"][option] = {"var": new}
        self.data["variables"][new] = self.data["variables"].pop(name)

    def set_variable(self, name, kind, value):
        """型と初期値を決める。valueがNoneなら初期値を書かない"""
        self._begin()
        variable = self.data["variables"][name]
        variable["type"] = kind
        if value is None:
            variable.pop("value", None)
        else:
            variable["value"] = value

    def set(self, where, section, name, value):
        """値を書く。Noneなら消す。sectionは"layout.columns.0"のような区分の場所で、Noneならノードの直下(id)"""
        self._begin()
        node = self.node(where)
        if (section, name) == ("layout", "manager"):
            self._set_manager(node, value)
            return
        path = section.split(".") if section else []
        owners = [node]
        for key in path:
            owners.append(owners[-1].setdefault(key, {}))
        if value is None:
            owners[-1].pop(name, None)
        else:
            owners[-1][name] = value
        for key, owner in reversed(list(zip(path, owners))):    # 空になった区分は残さない
            if not owner[key]:
                del owner[key]

    @staticmethod
    def _set_manager(node, manager):
        """並べ方を変え、子の置き方を新しい並べ方の初期値にする"""
        layout = node.get("layout", {})
        if layout.get("manager") == manager:
            return
        keep = {"propagate"} if manager in ("pack", "grid") else set()
        node["layout"] = {"manager": manager, **{k: v for k, v in layout.items() if k in keep}}
        children = node.get("children", [])
        for i, child in enumerate(children):
            Document._place(child, default_placement(manager, children[:i], child["id"]))

    @staticmethod
    def _place(node, placement):
        if placement:
            node["placement"] = placement
        else:
            node.pop("placement", None)

    def _find(self, wanted):
        return next(where for where, node in self.walk() if node is wanted)

    def next_id(self, class_name):
        used, n = set(self.names()), 1
        base = class_name.split(".")[-1].lower()
        while f"{base}{n}" in used:
            n += 1
        return f"{base}{n}"

    def _insert(self, parent, node, index, placement, row):
        """parentの子にする。rowは、gridで先に空けておく行"""
        if parent["class"] in LAYOUT_CLASSES and container_kind(parent) is None:
            parent["layout"] = {"manager": "grid"}
        children = parent.setdefault("children", [])
        if row is not None:
            self._open_row(parent, row)
        self._place(node, placement or default_placement(container_kind(parent), children, node["id"]))
        children.insert(len(children) if index is None else index, node)

    @staticmethod
    def _open_row(parent, row):
        """gridのrowより下を1行ずつ下げる。またがっている部品は伸ばす"""
        children = parent["children"]
        for child, (top, _, span, _) in zip(children, grid_cells(children)):
            if top >= row:
                child.setdefault("placement", {})["row"] = top + 1
            elif top + span > row:
                child.setdefault("placement", {}).update(row=top, rowspan=span + 1)
        rows = parent.get("layout", {}).get("rows")
        if rows:
            parent["layout"]["rows"] = {str(int(k) + (int(k) >= row)) if k.isdigit() else k: v for k, v in rows.items()}

    def add(self, where, class_name, index=None, placement=None, row=None):
        """whereの子として部品を足し、その場所を返す"""
        parent = self.node(where)
        if not can_have_children(parent):
            raise TkuiError(f"{parent['id']}には部品を入れられません")
        self._begin()
        node = {"id": self.next_id(class_name), "class": class_name}
        if class_name in WITH_TEXT:
            node["options"] = {"text": node["id"]}
        if class_name in LAYOUT_CLASSES:
            node["layout"] = {"manager": "grid"}
        self._insert(parent, node, index, placement, row)
        return self._find(node)

    def remove(self, where):
        """部品を中身ごと消し、親の場所を返す"""
        if not where:
            raise TkuiError("ウィンドウ自身は消せません")
        self._begin()
        self._take(where)
        return where[:-1]

    def _take(self, where):
        parent = self.parent(where)
        node = parent["children"].pop(where[-1])
        if not parent["children"]:
            del parent["children"]
        return node

    def move(self, where, to, index=None, placement=None, row=None):
        """部品をtoの子にする。indexとrowは、部品を抜いた後の位置。新しい場所を返す"""
        if not where:
            raise TkuiError("ウィンドウ自身は動かせません")
        if to[:len(where)] == where:
            raise TkuiError("自分の中へは動かせません")
        parent = self.node(to)
        if not can_have_children(parent):
            raise TkuiError(f"{parent['id']}には部品を入れられません")
        self._begin()
        if placement is None and container_kind(parent) == container_kind(self.parent(where)):
            placement = self.node(where).get("placement")
        if container_kind(parent) == "grid":    # 抜いた後も、rowの無い兄弟の行が変わらないようにする
            children = parent.get("children", [])
            for child, cell in zip(children, grid_cells(children)):
                child.setdefault("placement", {}).setdefault("row", cell[0])
        node = self._take(where)
        self._insert(parent, node, index, placement, row)
        return self._find(node)

    def nudge(self, where, dx, dy):
        """同じ親の中で1つ動かす。gridは隣のマス(部品があれば入れ替え)、placeは1文字分、ほかは順番。
        動かせなければNone、動かせれば新しい場所を返す"""
        parent = self.parent(where)
        if not where or parent is None:
            return None
        children, i = parent["children"], where[-1]
        kind = container_kind(parent)
        if kind == "grid":
            cells = grid_cells(children)
            row, column, rowspan, columnspan = cells[i]
            target = (row + dy, column + dx)
            if min(target) < 0:
                return None
            # 動く向きで、最初に重なる部品と入れ替える
            hit = next((j for j, (r, c, rs, cs) in enumerate(cells) if j != i
                        and r < target[0] + rowspan and target[0] < r + rs
                        and c < target[1] + columnspan and target[1] < c + cs), None)
            self._begin()
            if hit is not None:
                other = cells[hit]
                target = (other[0] if dy else row, other[1] if dx else column)
                children[hit].setdefault("placement", {}).update(
                    {"row": row, "column": other[1]} if dy else {"row": other[0], "column": column})
            children[i].setdefault("placement", {}).update(row=target[0], column=target[1])
            return where
        if kind == "place":
            self._begin()
            placement = children[i].setdefault("placement", {})
            for key, delta in (("x", dx * 8), ("y", dy * 16)):
                if delta:
                    placement[key] = placement.get(key, 0) + delta
            return where
        j = i + (dx or dy)
        if not 0 <= j < len(children):
            return None
        self._begin()
        children.insert(j, children.pop(i))
        return where[:-1] + (j,)
