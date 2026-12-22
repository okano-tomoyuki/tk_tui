"""属性の種類と、入力欄の文字列と値の変換。オプションの種類は、実物のウィジェットに不正な値を渡した
ときのエラーから割り出す(tk-designerのinfer.tsと同じ考え方)。"""
import keyword
import re
import tkinter as tk
from tkinter import ttk

from tkui import grid_cells, signature

ANCHORS = ("n", "ne", "e", "se", "s", "sw", "w", "nw", "center")
TEXT_LIKE = "text textvariable image compound width state style"
FRAME = "padding relief borderwidth width height style"
CLASSIC_FRAME = "background relief borderwidth width height padx pady"

# 初めから一覧に出すオプション。ほかは「すべてのオプション」で出す
COMMON = {name: options.split() for name, options in {
    "tk.Tk": "background padx pady",
    "tk.Toplevel": "background padx pady",
    "tk.Frame": CLASSIC_FRAME,
    "tk.LabelFrame": "text labelanchor " + CLASSIC_FRAME,
    "tk.Text": "width height wrap font state background foreground undo",
    "tk.Listbox": "listvariable selectmode height width exportselection font",
    "tk.Canvas": "width height background scrollregion highlightthickness",
    "ttk.Frame": FRAME,
    "ttk.Labelframe": "text labelanchor " + FRAME,
    "ttk.Notebook": "width height padding style",
    "ttk.PanedWindow": "orient width height style",
    "ttk.Button": TEXT_LIKE,
    "ttk.Label": TEXT_LIKE + " anchor justify wraplength font foreground",
    "ttk.Separator": "orient style",
    "ttk.Progressbar": "orient length mode maximum value variable style",
    "ttk.Scrollbar": "orient style",
    "ttk.Entry": "textvariable width state show justify font style",
    "ttk.Spinbox": "textvariable from to increment values width state style",
    "ttk.Scale": "orient from to variable value length style",
    "ttk.Checkbutton": "text variable onvalue offvalue state style",
    "ttk.Radiobutton": "text variable value state style",
    "ttk.Combobox": "textvariable values state width height justify style",
    "ttk.Treeview": "columns show selectmode height displaycolumns style",
}.items()}

# 部品の一覧。分類とクラスはtk-designerのパレットと同じ
PALETTE = [(title, names.split()) for title, names in (
    ("入れ物", "ttk.Frame ttk.Labelframe ttk.Notebook ttk.PanedWindow tk.Frame tk.LabelFrame"),
    ("基本", "ttk.Button ttk.Label"),
    ("入力", "ttk.Entry ttk.Spinbox ttk.Scale tk.Text"),
    ("選択", "ttk.Checkbutton ttk.Radiobutton ttk.Combobox tk.Listbox ttk.Treeview"),
    ("表示", "ttk.Separator ttk.Progressbar tk.Canvas"),
    ("その他", "ttk.Scrollbar"))]

ALL_VARIABLES = ("StringVar", "IntVar", "DoubleVar", "BooleanVar")
VARIABLES = {
    "ttk.Progressbar": ("DoubleVar", "IntVar"),
    "ttk.Scale": ("DoubleVar", "IntVar"),
    "ttk.Checkbutton": ("BooleanVar", "IntVar", "StringVar"),
    "ttk.Radiobutton": ("StringVar", "IntVar"),
}
EDITABLE = ("ttk.Entry", "ttk.Spinbox", "ttk.Combobox")
LISTS = {("ttk.Spinbox", "values"), ("ttk.Combobox", "values"), ("ttk.Treeview", "columns"),
         ("ttk.Treeview", "displaycolumns")}

# tk_tuiにはあるが、本物のTkには無いもの
NOT_IN_TK = {("ttk.Frame", "background"), ("ttk.Labelframe", "background")} | {
    (c, o) for c in ("tk.Checkbutton", "tk.Radiobutton") for o in ("default", "repeatdelay", "repeatinterval")}

# commandを使えるクラスと、イベントの候補(共通のものの前に並べる)
COMMANDS = {"ttk.Button", "ttk.Spinbox", "ttk.Scale", "ttk.Checkbutton", "ttk.Radiobutton"}
EVENTS = {name: events.split() for name, events in {
    "ttk.Notebook": "<<NotebookTabChanged>>",
    "ttk.Entry": "<Return> <KeyRelease>",
    "ttk.Spinbox": "<Return> <<Increment>> <<Decrement>>",
    "tk.Text": "<<Modified>> <<Selection>> <KeyRelease>",
    "ttk.Combobox": "<<ComboboxSelected>> <Return>",
    "tk.Listbox": "<<ListboxSelect>>",
    "ttk.Treeview": "<<TreeviewSelect>> <<TreeviewOpen>> <<TreeviewClose>>",
}.items()}
COMMON_EVENTS = ("<Button-1> <Double-Button-1> <ButtonRelease-1> <Button-3> <Enter> <Leave> <FocusIn> <FocusOut>"
                 " <KeyPress> <Configure>").split()
NEW_VARIABLE = "(新しい変数)"

PROBE = "__tkd_invalid__"
MESSAGES = [(re.compile(pattern), kind) for pattern, kind in (
    ("unknown color name ", "color"),
    ("bad screen distance ", "distance"),
    ("expected integer but got ", "integer"),
    ("expected floating-point number but got ", "number"),
    ("expected boolean value but got ", "boolean"),
)]
ENUM = re.compile(r'bad [\w ]+ ".*": must be (.+)$')


class Field:
    """1つの属性。sectionは画面定義での置き場所("layout.columns.0"など。Noneはノードの直下)"""

    def __init__(self, section, name, kind, values=(), default="", counts=(), label=None):
        self.section, self.name, self.kind = section, name, kind
        self.label = label or name
        self.values, self.default, self.counts = tuple(values), default, counts


def widget_class(name):
    """"ttk.Button"などからtkinterのクラスを得る。無ければNone"""
    library, _, member = name.partition(".")
    cls = getattr({"tk": tk, "ttk": ttk}.get(library), member, None)
    return cls if isinstance(cls, type) and issubclass(cls, tk.BaseWidget) else None


def _probe(widget, class_name, option, default, db_class):
    if option in ("textvariable", "listvariable"):
        return Field("options", option, "variable", ("StringVar",), default)
    if db_class == "Variable":
        return Field("options", option, "variable", VARIABLES.get(class_name, ALL_VARIABLES), default)
    if option == "command" and class_name in COMMANDS:
        return Field("options", option, "handler", default=signature(class_name))
    if db_class.endswith("Command"):
        return Field("options", option, "callback", (), default)
    if (class_name, option) in LISTS:
        return Field("options", option, "list", (), default)
    if option == "state" and class_name.startswith("ttk."):
        values = ("normal", "disabled") + (("readonly",) if class_name in EDITABLE else ())
        return Field("options", option, "enum", values, default)
    if option == "padding":     # 1つから4つの距離
        return Field("options", option, "string", (), default)
    if db_class == "Font":
        return Field("options", option, "font", (), default)
    try:
        widget.configure(**{option: PROBE})
    except tk.TclError as e:
        message = str(e)
        for pattern, kind in MESSAGES:
            if pattern.match(message):
                return Field("options", option, kind, (), default)
        m = ENUM.match(message)
        if m:
            values = [v.strip() for v in re.sub(",? or ", ", ", m[1]).split(", ")]
            if all(re.fullmatch(r"[\w-]+", v) for v in values):
                return Field("options", option, "enum", values, default)
    return Field("options", option, "string", (), default)


_cache = {}


def options_of(master, class_name):
    """クラスのオプション(名前→Field)。別名は含まない"""
    if class_name in _cache:
        return _cache[class_name]
    cls = tk.Frame if class_name in ("tk.Tk", "tk.Toplevel") else widget_class(class_name)
    fields = {}
    if cls:
        widget = cls(master)
        for option, info in widget.configure().items():
            if len(info) == 5 and option not in (
                    "class", "colormap", "container", "visual") and (class_name, option) not in NOT_IN_TK:
                fields[option] = _probe(widget, class_name, option, str(info[3]), str(info[2]))
        widget.destroy()
    _cache[class_name] = fields
    return fields


WINDOW = [Field("window", "title", "string"), Field("window", "geometry", "geometry"),
          Field("window", "resizable", "booleans", default="true true"),
          Field("window", "minsize", "integers", counts=(2,)), Field("window", "maxsize", "integers", counts=(2,))]


def _placement(*rows):
    return [Field("placement", *row[:2], **row[2] if len(row) > 2 else {}) for row in rows]


_PADS = (("padx", "pad", {"default": "0"}), ("pady", "pad", {"default": "0"}),
         ("ipadx", "size", {"default": "0"}), ("ipady", "size", {"default": "0"}))
PLACEMENT = {
    "pack": _placement(
        ("side", "enum", {"values": ("top", "bottom", "left", "right"), "default": "top"}),
        ("fill", "enum", {"values": ("none", "x", "y", "both"), "default": "none"}),
        ("expand", "boolean", {"default": "false"}),
        ("anchor", "enum", {"values": ANCHORS, "default": "center"}), *_PADS),
    "grid": _placement(
        ("row", "count", {"default": "前の行の次"}), ("column", "count", {"default": "0"}),
        ("rowspan", "positive", {"default": "1"}), ("columnspan", "positive", {"default": "1"}),
        ("sticky", "sticky", {"default": "中央"}), *_PADS),
    "place": _placement(
        *((name, "number", {"default": "0"}) for name in ("x", "y", "relx", "rely")),
        *((name, "size", {}) for name in ("width", "height", "relwidth", "relheight")),
        ("anchor", "enum", {"values": ANCHORS, "default": "nw"}),
        ("bordermode", "enum", {"values": ("inside", "outside", "ignore"), "default": "inside"})),
    "notebook": _placement(
        ("text", "string"), ("underline", "integer", {"default": "-1"}), ("sticky", "sticky", {"default": "nsew"}),
        ("padding", "numbers", {"counts": (1, 2, 4), "default": "0"}),
        ("state", "enum", {"values": ("normal", "disabled", "hidden"), "default": "normal"})),
    "paned": _placement(("weight", "count", {"default": "0"})),
}


def event_fields(node, options):
    """commandと、bindの一覧と、bindを足す欄"""
    fields = [options["command"]] if "command" in options and options["command"].kind == "handler" else []
    bindings = [b for b in node.get("bindings", []) if isinstance(b, dict)]
    fields += [Field(f"bindings.{i}", "handler", "handler", label=str(b.get("sequence"))) for i, b in enumerate(bindings)]
    used = [b.get("sequence") for b in bindings]
    events = [e for e in EVENTS.get(node["class"], []) + COMMON_EVENTS if e not in used]
    return fields + [Field("bindings", "add", "sequence", events, label="+ bind")]


# 変数の属性。sectionの"@variable"は、部品ではなく変数を表す
VARIABLE = [Field("@variable", "name", "variable name", label="名前"),
            Field("@variable", "type", "choice", ALL_VARIABLES, label="型"),
            Field("@variable", "value", "variable value", label="初期値")]
VALUE_KINDS = {"StringVar": "string", "IntVar": "integer", "DoubleVar": "number", "BooleanVar": "boolean"}


def layout_fields(node, every):
    """入れ物の、子の並べ方の属性。everyなら行と列の細かい設定も出す"""
    fields = [Field("layout", "manager", "choice", ("grid", "pack", "place"))]
    layout = node.get("layout", {})
    if layout.get("manager") in ("grid", "pack"):
        fields.append(Field("layout", "propagate", "boolean", default="true"))
    if layout.get("manager") == "grid":
        cells = grid_cells(node.get("children", []))
        for section, label, at in (("columns", "列", 1), ("rows", "行", 0)):
            count = max([cell[at] + cell[at + 2] for cell in cells]
                        + [int(i) + 1 for i in layout.get(section, {}) if i.isdigit()], default=0)
            for i in range(min(count, 100)):
                for name in ("weight", "minsize", "pad", "uniform") if every else ("weight",):
                    fields.append(Field(f"layout.{section}.{i}", name, "string" if name == "uniform" else "count",
                                        default="" if name == "uniform" else "0", label=f"{label}{i} {name}"))
    return fields


def show(value):
    """値を入力欄の文字列にする"""
    if value is None:
        return ""
    if isinstance(value, bool):
        return "true" if value else "false"
    if isinstance(value, dict):
        return str(value.get("var", value.get("handler", "")))
    if isinstance(value, list):
        return " ".join("{" + show(v) + "}" if isinstance(v, list) else show(v) for v in value)
    return str(value)


def _number(text):
    if not re.fullmatch(r"-?(\d+(\.\d*)?|\.\d+)", text):
        raise ValueError("数値を入力してください")
    value = float(text)
    return int(value) if value.is_integer() else value


def _integer(text):
    if not re.fullmatch(r"-?\d+", text):
        raise ValueError("整数を入力してください")
    return int(text)


def _boolean(text):
    if text.lower() in ("true", "1", "yes", "on"):
        return True
    if text.lower() in ("false", "0", "no", "off"):
        return False
    raise ValueError("trueかfalseを入力してください")


def parse(field, text):
    """入力欄の文字列を値にする。空ならNone(書かない = 既定値)。不正ならValueError"""
    t = text.strip()
    kind = field.kind
    if t == "":
        if kind == "choice":
            raise ValueError(" ".join(field.values) + " のどれかを選んでください")
        return None
    if kind == "string":
        return text     # 前後の空白にも意味がある
    if kind == "integer":
        return _integer(t)
    if kind in ("count", "positive"):
        value = _integer(t)
        if value < (kind == "positive"):
            raise ValueError("1以上の整数を入力してください" if kind == "positive" else "0以上の整数を入力してください")
        return value
    if kind == "number":
        return _number(t)
    if kind == "size":
        value = _number(t)
        if value < 0:
            raise ValueError("0以上の数値を入力してください")
        return value
    if kind == "boolean":
        return _boolean(t)
    if kind == "distance":
        return t if re.fullmatch(r"-?\d+(\.\d+)?[cimp]", t) else _number(t)
    if kind in ("enum", "choice"):
        if t not in field.values:
            raise ValueError("使える値: " + " ".join(field.values))
        return t
    if kind == "variable":
        return {"var": t}
    if kind == "handler":
        return {"handler": t}
    if kind == "sequence":
        if not re.fullmatch(r"<.+>", t):
            raise ValueError("<Return> や <<ComboboxSelected>> の形で入力してください")
        return t
    if kind == "sticky":
        if not set(t) <= set("nsew") or len(set(t)) != len(t):
            raise ValueError("n s e w を重ねずに組み合わせてください")
        return t
    if kind == "geometry":
        if not re.fullmatch(r"(\d+x\d+)?([+-]\d+[+-]\d+)?", t):
            raise ValueError("400x300 か 400x300+100+50 の形で入力してください")
        return t
    if kind in ("pad", "numbers", "integers", "booleans"):
        parts = t.split()
        counts = {"pad": (1, 2), "booleans": (2,)}.get(kind, field.counts)
        if len(parts) not in counts:
            raise ValueError("空白で区切って" + "か".join(map(str, counts)) + "個入力してください")
        values = [{"integers": _integer, "booleans": _boolean}.get(kind, _number)(p) for p in parts]
        if kind != "booleans" and min(values) < 0:
            raise ValueError("0以上の値を入力してください")
        return values if len(values) > 1 else values[0]
    return t


def _check_member(name):
    """生成するコードのメンバの名前として使えなければ理由を返す"""
    if not re.fullmatch(r"[A-Za-z_][A-Za-z0-9_]*", name):
        return "英字・数字・_ だけで、数字以外から始めてください"
    if keyword.iskeyword(name) or name.startswith("tkd_") or "__" in name or re.match("_[A-Z]", name):
        return f"{name} は生成するコードで使えない名前です"
    if any(hasattr(cls, name) for cls in (tk.Tk, tk.Toplevel, tk.LabelFrame, ttk.Labelframe)):
        return f"{name} はtkinterのウィンドウが持つ名前なので使えません"
    return None


def check_id(document, where, name):
    """ウィジェットの名前として使えなければ理由を返す"""
    if not where:       # ルートの名前は、生成するコードのメンバにならない
        if not re.fullmatch(r"[A-Za-z_][A-Za-z0-9_]*", name):
            return _check_member(name)
    elif _check_member(name):
        return _check_member(name)
    if name != document.node(where)["id"] and name in document.names():
        return f"{name} はすでに使われています"
    return None


def check_variable(document, old, name):
    return _check_member(name) or (f"{name} はすでに使われています" if name != old and name in document.names() else None)


def check_handler(document, name, wanted, current):
    """イベント処理の名前。引数の形(wanted)が同じなら、ほかと共用できる。currentは今の名前"""
    problem = _check_member(name)
    if problem or name == current:
        return problem
    known = document.handlers().get(name)
    if known is None:
        return f"{name} はすでに使われています" if name in document.names() else None
    return None if known == wanted else f"{name} は、引数の違うイベントで使われています"
