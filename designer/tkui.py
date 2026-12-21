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

    def set(self, where, section, name, value):
        """値を書く。Noneなら消す。sectionがNoneならノードの直下(id)。空になった区分は残さない"""
        node = self.node(where)
        if section is None:
            node[name] = value
            return
        if value is None:
            node.get(section, {}).pop(name, None)
            if not node.get(section, True):
                del node[section]
        else:
            node.setdefault(section, {})[name] = value
