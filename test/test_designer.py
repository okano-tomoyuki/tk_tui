"""デザイナー(designer/)のテスト。make python-testで実行する。"""
import json
import os
import shutil
import subprocess
import sys
import tempfile
import textwrap
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
DESIGNER = os.path.join(os.path.dirname(HERE), "designer")
PACKAGE = os.environ.get("TUITK_PACKAGE", os.path.join(os.path.dirname(HERE), "build", "python"))
sys.path.insert(0, DESIGNER)

import tkui  # noqa: E402

SAMPLE = {
    "formatVersion": 1,
    "variables": {"user": {"type": "StringVar", "value": "x"}, "mode": {"type": "IntVar", "value": 1}},
    "root": {
        "id": "main", "class": "tk.Tk", "window": {"title": "Sample", "geometry": "320x160"},
        "layout": {"manager": "grid", "columns": {"1": {"weight": 1}}},
        "children": [
            {"id": "name_label", "class": "ttk.Label", "options": {"text": "Name:"},
             "placement": {"row": 0, "column": 0, "padx": [8, 16]}},
            {"id": "name_entry", "class": "ttk.Entry", "options": {"textvariable": {"var": "user"}},
             "placement": {"row": 0, "column": 1, "sticky": "ew"},
             "bindings": [{"sequence": "<Return>", "handler": "on_return"}]},
            {"id": "ok", "class": "ttk.Button", "options": {"text": "OK", "command": {"handler": "on_ok"}},
             "placement": {"row": 1, "column": 1}},
            {"id": "tabs", "class": "ttk.Notebook", "placement": {"row": 2, "column": 0, "columnspan": 2}, "children": [
                {"id": "page1", "class": "ttk.Frame", "placement": {"text": "One"}, "layout": {"manager": "pack"},
                 "children": [{"id": "in1", "class": "ttk.Label", "options": {"text": "first"}}]},
                {"id": "page2", "class": "ttk.Frame", "placement": {"text": "Two"}, "layout": {"manager": "pack"},
                 "children": [{"id": "in2", "class": "ttk.Label", "options": {"text": "second"}}]}]},
        ],
    },
}

HELPERS = '''
import json, sys
sys.path.insert(0, {designer!r})
import tkinter as tk
from tkinter import messagebox
import fields, generate, tkui
from app import App
path = {path!r}
app = App(path); app.update()
S = app.surface
def lines(): return app.tk.splitlist(app.tk.call("tuitk::screen"))
def click(w, dx=0, dy=0):
    x, y = (w.winfo_rootx() + dx) // 8, (w.winfo_rooty() + dy) // 16
    app.tk.eval(f"tuitk::inject press 1 {{x}} {{y}}; tuitk::inject release 1 {{x}} {{y}}"); app.update()
def pick(name): app.properties.selection_set(name); app.update()
def put(name, text): pick(name); app.value.set(text); ok = app.commit(); app.update(); return ok
def node(): return app.document.node(app.where)
def at(*where): app.select(where); app.update()
def saved():
    with open(path, encoding="utf-8") as f: return json.load(f)
'''


class DesignerTest(unittest.TestCase):
    maxDiff = None

    def app(self, code, data=SAMPLE, text=None):
        """見本を開いたデザイナーの中でcodeを実行し、標準出力を返す"""
        with tempfile.TemporaryDirectory() as d:
            path = os.path.join(d, "screen.tkui.json")
            with open(path, "w", encoding="utf-8", newline="") as f:
                f.write(tkui.serialize(data) if text is None else text)
            script = os.path.join(d, "run.py")
            with open(script, "w", encoding="utf-8") as f:
                f.write(HELPERS.format(designer=DESIGNER, path=path) + textwrap.dedent(code))
            env = dict(os.environ, PYTHONPATH=PACKAGE, TUITK_BACKEND="headless", TUITK_SIZE="110x36",
                       PYTHONIOENCODING="utf-8")
            p = subprocess.run([sys.executable, "-m", "tuitkinter", "--pixels", "8x16", script], env=env,
                               capture_output=True, encoding="utf-8", timeout=20, stdin=subprocess.DEVNULL)
            self.assertEqual((p.returncode, p.stderr), (0, ""))
            return p.stdout.replace("\r\n", "\n")

    # ---- ファイル --------------------------------------------------------

    def test_serialize(self):
        data = {"zz": 1, "root": {"children": [], "class": "tk.Tk", "id": "a", "options": {
            "b10": 1.0, "b2": [4, 0.5], "font": ["Arial", 12, ["bold"]], "a_b": 0.00001, "ab": 1e-7}},
            "formatVersion": 1, "$schema": "日本\n"}
        self.assertEqual(tkui.serialize(data), textwrap.dedent('''\
            {
              "$schema": "日本\\n",
              "formatVersion": 1,
              "root": {
                "id": "a",
                "class": "tk.Tk",
                "options": {
                  "a_b": 0.00001,
                  "ab": 1e-7,
                  "b2": [4, 0.5],
                  "b10": 1,
                  "font": [
                    "Arial",
                    12,
                    ["bold"]
                  ]
                },
                "children": []
              },
              "zz": 1
            }
            '''))

    def test_bad_files(self):
        with tempfile.TemporaryDirectory() as d:
            path = os.path.join(d, "a.tkui.json")
            for text, message in (("{", "JSON"), ("[]", "画面定義"), ('{"formatVersion": 2}', "formatVersion 2"),
                                  ('{"formatVersion": 1}', "root"), ('{"formatVersion": 1, "root": {"id": "a"}}', "root"),
                                  ('{"formatVersion":1,"root":{"id":"a","class":"tk.Tk","children":[1]}}', "children[0]"),
                                  ('{"formatVersion":1,"root":{"id":"a","class":"tk.Tk","options":[]}}', "root.options")):
                with open(path, "w", encoding="utf-8") as f:
                    f.write(text)
                with self.assertRaises(tkui.TkuiError) as e:
                    tkui.Document(path)
                self.assertIn(message, str(e.exception))

    def test_save_keeps_unknown_keys_and_newlines(self):
        data = dict(SAMPLE, future={"a": [1]})
        text = tkui.serialize(data).replace("\n", "\r\n")
        out = self.app("""
            print(app.document.dirty, app.title())
            print(put("window.title", "新しい"), app.document.dirty, app.title())
            print(app.save(), app.document.dirty, app.title(), saved()["future"], saved()["root"]["window"]["title"])
            raw = open(path, "rb").read(); print(raw.count(b"\\r\\n") == raw.count(b"\\n"))
            """, text=text)
        self.assertEqual(out.split("\n"), [
            "False screen.tkui.json - tkdesign", "True True *screen.tkui.json - tkdesign",
            "True False screen.tkui.json - tkdesign {'a': [1]} 新しい", "True", ""])

    def test_changed_on_disk(self):
        out = self.app("""
            asked = []
            messagebox.askyesno = lambda *a, **k: asked.append(1) or len(asked) > 1
            put("window.title", "A")
            with open(path, "a") as f: f.write(" ")
            print(app.save(), app.document.dirty); print(app.save(), app.document.dirty, len(asked)); print(app.save(), len(asked))
            """)
        self.assertEqual(out, "False True\nTrue False 2\nTrue 2\n")

    def test_quit(self):
        out = self.app("""
            answers = [None, False]; closed = []
            messagebox.askyesnocancel = lambda *a, **k: answers.pop(0)
            app.destroy = lambda: closed.append(1)
            put("window.title", "A"); app.quit_app(); print(len(closed)); app.quit_app(); print(len(closed), saved()["root"]["window"]["title"])
            messagebox.askyesnocancel = lambda *a, **k: True
            app.quit_app(); print(len(closed), saved()["root"]["window"]["title"])
            """)
        self.assertEqual(out, "0\n1 Sample\n2 A\n")

    # ---- 編集画面 --------------------------------------------------------

    def test_shows_real_widgets(self):
        out = self.app("""
            text = "\\n".join(lines())
            print(all(s in text for s in ("Sample", "Name:", "[ OK ]", "One", "Two", "first")), "second" in text, S.problems)
            w = S.widgets
            print(w[()].winfo_width(), w[()].winfo_height(), w[(0,)].winfo_class(), w[(1,)].get(), w[(3, 0)].winfo_class())
            """)
        self.assertEqual(out, "True False []\n320 160 TLabel x TFrame\n")

    def test_click_selects_without_running(self):
        out = self.app("""
            for where in ((0,), (1,), (2,), (3, 0, 0)): click(S.widgets[where]); print(node()["id"], app.tree.selection(), end=" ")
            print(); tabs = S.widgets[(3,)]
            x = next(x for x in range(0, 200, 8) if str(tabs.tk.call(tabs, "identify", "tab", x, 0)) == "1")
            click(tabs, x); print(node()["id"], S.widgets[(3, 1, 0)].winfo_ismapped())
            click(S.window); print(node()["id"])
            app.event_generate("<Tab>"); print(str(app.focus_get()).startswith(str(S.window)))
            """)
        self.assertEqual(out, "name_label ('n0',) name_entry ('n1',) ok ('n2',) in1 ('n3.0.0',) \npage2 1\nmain\nFalse\n")

    def test_tree_selects_hidden_tab(self):
        out = self.app("""
            app.tree.selection_set("n3.1.0"); app.update()
            print(node()["id"], S.widgets[(3, 1, 0)].winfo_ismapped(), app.properties.item("None.id", "values"))
            marks = [S.canvas.coords(i) for i in S.canvas.find_withtag("#ffaf00")]; w = S.widgets[app.where]
            print(len(marks), marks[1][0] - marks[0][0] - 8 == w.winfo_width())
            """)
        self.assertEqual(out, "in2 1 ('in2',)\n2 True\n")

    def test_problems_do_not_stop_the_display(self):
        data = {"formatVersion": 1, "root": {"id": "r", "class": "ttk.Frame", "layout": {"manager": "pack"}, "children": [
            {"id": "a", "class": "ttk.Nothing"}, {"id": "b", "class": "ttk.Label", "options": {"text": "B", "image": "none", "foo": 1}},
            {"id": "c", "class": "ttk.Label", "options": {"text": "C", "textvariable": {"var": "v"}}, "placement": {"side": "left", "row": 1}},
            {"id": "d", "class": "ttk.Frame", "children": [{"id": "e", "class": "ttk.Label", "options": {"text": "E"}}]},
            {"id": "f", "class": "tk.Toplevel"}]}}
        out = self.app("""
            for where, text in S.problems: print(app.document.node(where)["id"], text.split(":")[0])
            print(all(any(s in l for l in lines()) for s in "BCE"), S.widgets[(2,)].pack_info()["side"])
            at(0); print(app.status.cget("text"))
            """, data)
        self.assertEqual(out, "a ttk.Nothingは使えません\nb foo\nb image\nc textvariable\nc row\nd 子の並べ方(layout)がありません\n"
                              "f tk.Toplevelはルートにしか使えません\nTrue left\n問題: ttk.Nothingは使えません\n")

    # ---- 属性 ------------------------------------------------------------

    def test_edit_values(self):
        out = self.app("""
            at(0)
            put("options.text", " 名前 "); put("placement.padx", "8 24"); put("placement.pady", "16"); put("placement.sticky", "ew")
            put("options.anchor", "e"); put("options.wraplength", "2c"); print(json.dumps(node(), ensure_ascii=False, sort_keys=True))
            print(S.widgets[(0,)].cget("text"), S.widgets[(0,)].grid_info()["padx"], app.properties.set("placement.padx", "value"))
            for name in ("text", "anchor", "wraplength"): put("options." + name, "")
            print("options" in node(), app.properties.set("placement.rowspan", "value"), app.properties.set("placement.pady", "value"))
            at(); put("window.geometry", "400x200"); put("window.resizable", "true false"); put("window.minsize", "80 32")
            print(node()["window"], S.widgets[()].winfo_width())
            """)
        self.assertEqual(out.split("\n"), [
            '{"class": "ttk.Label", "id": "name_label", "options": {"anchor": "e", "text": " 名前 ", "wraplength": "2c"}, '
            '"placement": {"column": 0, "padx": [8, 24], "pady": 16, "row": 0, "sticky": "ew"}}',
            " 名前  (8, 24) 8 24", "False (1) 16",
            "{'title': 'Sample', 'geometry': '400x200', 'resizable': [True, False], 'minsize': [80, 32]} 400", ""])

    def test_bad_values_are_refused(self):
        out = self.app("""
            before = tkui.serialize(app.document.data)
            for where, name, text in (((0,), "None.id", "1a"), ((0,), "None.id", "ok"), ((0,), "None.id", "user"), ((0,), "None.id", "on_ok"),
                    ((0,), "None.id", "class"), ((0,), "None.id", "title"), ((0,), "None.id", ""), ((0,), "placement.row", "-1"),
                    ((0,), "placement.padx", "1 2 3"), ((0,), "placement.sticky", "nn"), ((0,), "options.state", "active"),
                    ((0,), "options.textvariable", "none"), ((0,), "options.wraplength", "abc"), ((), "window.geometry", "10"),
                    ((3, 0), "placement.padding", "1 2 3"), ((0,), "placement.rowspan", "0")):
                at(*where); print(put(name, text), end=" "); app.tk.eval("event generate [focus] <Escape>"); app.update()
            print(); print(before == tkui.serialize(app.document.data))
            """)
        self.assertEqual(out, "False " * 16 + "\nTrue\n")

    def test_double_click_edits_the_text(self):
        out = self.app("""
            click(S.widgets[(2,)]); click(S.widgets[(2,)]); print(app.focus_get() is app.entry, app.editing[-1].name, app.where)
            """)
        self.assertEqual(out, "True text (2,)\n")

    def test_bad_value_keeps_the_place(self):
        out = self.app("""
            at(0); pick("placement.row"); app.value.set("x"); click(S.widgets[(1,)])
            print(app.where, app.editing[-1].name, app.tree.selection(), app.properties.selection())
            app.value.set("1"); click(S.widgets[(2,)]); print(app.where, app.document.node((0,))["placement"]["row"])
            """)
        self.assertEqual(out, "(0,) row ('n0',) ('placement.row',)\n(2,) 1\n")

    def test_rename(self):
        out = self.app("""
            at(0); print(put("None.id", "caption"), app.tree.item("n0", "text"), node()["id"], put("None.id", "caption"))
            """)
        self.assertEqual(out, "True caption <Label> caption True\n")

    def test_keyboard(self):
        out = self.app("""
            def key(*keys):
                for k in keys: app.tk.eval(f"event generate [focus] {k}"); app.update()
            app.tree.focus_force(); app.update()
            key("<Down>"); print(node()["id"]); key("<Tab>"); print(app.focus_get() is app.properties)
            pick("options.text"); app.properties.focus("options.text"); key("<Return>"); print(app.focus_get() is app.entry)
            key("<Control-a>", "<End>", "!", "<Return>"); print(node()["options"]["text"], app.focus_get() is app.properties)
            key("<Return>", "?", "<Escape>"); print(node()["options"]["text"], app.value.get()); key("<Control-s>"); print(app.document.dirty)
            """)
        self.assertEqual(out, "name_label\nTrue\nTrue\nName:! True\nName:! Name:!\nFalse\n")

    def test_variables_and_all_options(self):
        out = self.app("""
            at(1); pick("options.textvariable"); print(app.combo.cget("values"))
            put("options.textvariable", ""); print("options" in node()); put("options.textvariable", "user"); print(node()["options"])
            pick("options.justify"); n = len(app.rows); app.show_all.set(True); app._fill_properties()
            print(len(app.rows) > n, app.properties.selection(), "options.exportselection" in app.rows, "options.command" in app.rows)
            at(2); print("options.command" in app.rows); pick("options.command"); print(app.editing[-1].kind)
            """)
        self.assertEqual(out, "('', 'user', '(新しい変数)')\nFalse\n{'textvariable': {'var': 'user'}}\n"
                              "True ('options.justify',) True False\nTrue\nhandler\n")

    # ---- 構造の変更 ------------------------------------------------------

    def document(self, data):
        with tempfile.TemporaryDirectory() as d:
            path = os.path.join(d, "a.tkui.json")
            with open(path, "w", encoding="utf-8") as f:
                f.write(json.dumps(data))
            return tkui.Document(path)

    @staticmethod
    def grid(*cells, **layout):
        return {"formatVersion": 1, "root": {"id": "r", "class": "ttk.Frame", "layout": {"manager": "grid", **layout}, "children": [
            {"id": name, "class": "ttk.Label", "placement": dict(zip(("row", "column", "rowspan", "columnspan"), cell))}
            for name, *cell in cells]}}

    @staticmethod
    def cells(document):
        children = document.root.get("children", [])
        return {c["id"]: cell[:2 if cell[2:] == (1, 1) else 4] for c, cell in zip(children, tkui.grid_cells(children))}

    def test_document_add_remove_move(self):
        d = self.document(SAMPLE)
        self.assertEqual(d.add((), "ttk.Button"), (4,))
        self.assertEqual(d.node((4,)), {"id": "button1", "class": "ttk.Button", "options": {"text": "button1"},
                                        "placement": {"row": 3, "column": 0}})
        self.assertEqual(d.add((3, 0), "ttk.Frame"), (3, 0, 1))
        self.assertEqual(d.node((3, 0, 1)), {"id": "frame1", "class": "ttk.Frame", "layout": {"manager": "grid"}})
        self.assertEqual(d.add((3,), "tk.Text", 1), (3, 1))
        self.assertEqual(d.node((3, 1)), {"id": "text1", "class": "tk.Text", "placement": {"text": "text1"}})
        self.assertEqual(d.move((0,), (3, 0, 1)), (2, 0, 1, 0))        # 前の兄弟が抜けて、親の場所がずれる
        self.assertEqual(d.node((2, 0, 1, 0))["placement"], {"row": 0, "column": 0, "padx": [8, 16]})
        self.assertEqual(d.remove((2,)), ())
        self.assertEqual([c["id"] for c in d.root["children"]], ["name_entry", "ok", "button1"])
        before = tkui.serialize(d.data)
        for call in (lambda: d.remove(()), lambda: d.move((), ()), lambda: d.add((0,), "ttk.Label"), lambda: d.move((0,), (0,))):
            self.assertRaises(tkui.TkuiError, call)
        self.assertEqual(tkui.serialize(d.data), before)
        where = ()
        while where is not None:
            last, where = d.data, d.undo()
        self.assertEqual((tkui.serialize(last), d.dirty), (tkui.serialize(SAMPLE), False))
        while d.redo() is not None:
            pass
        self.assertEqual(tkui.serialize(d.data), before)

    def test_document_grid(self):
        d = self.document(self.grid(("a", 0, 0), ("b", 1, 0), ("c", 0, 1, 3), rows={"1": {"weight": 1}}))
        d.add((), "ttk.Label", placement={"row": 1, "column": 0}, row=1)
        self.assertEqual(self.cells(d), {"a": (0, 0), "b": (2, 0), "c": (0, 1, 4, 1), "label1": (1, 0)})
        self.assertEqual(d.root["layout"]["rows"], {"2": {"weight": 1}})
        d = self.document(self.grid(("a", 0, 0), ("b",), ("c",), ("d", 5, 2)))
        self.assertEqual(self.cells(d), {"a": (0, 0), "b": (1, 0), "c": (2, 0), "d": (5, 2)})
        d.move((0,), (), placement={"row": 5, "column": 0})             # rowの無い兄弟は動かない
        self.assertEqual(self.cells(d), {"a": (5, 0), "b": (1, 0), "c": (2, 0), "d": (5, 2)})

    def test_document_nudge(self):
        d = self.document(self.grid(("a", 0, 0), ("b", 1, 0), ("c", 2, 0, 1, 2)))
        self.assertIsNone(d.nudge((0,), 0, -1))
        d.nudge((0,), 0, 1)
        self.assertEqual(self.cells(d), {"a": (1, 0), "b": (0, 0), "c": (2, 0, 1, 2)})
        d.nudge((0,), 1, 0)
        self.assertEqual(self.cells(d)["a"], (1, 1))
        d.nudge((0,), 0, 1)
        self.assertEqual(self.cells(d), {"a": (2, 1), "b": (0, 0), "c": (1, 0, 1, 2)})
        d.set((), "layout", "manager", "pack")
        self.assertEqual([c.get("placement") for c in d.root["children"]], [None] * 3)
        self.assertEqual([d.nudge((0,), 0, 1), d.nudge((2,), 1, 0), d.nudge((2,), -1, 0)], [(1,), None, (1,)])
        d.set((), "layout", "manager", "place")
        d.nudge((0,), 1, 1)
        self.assertEqual(d.node((0,))["placement"], {"x": 8, "y": 16})

    def test_layout_properties(self):
        out = self.app("""
            print([f.label for f in app.rows.values() if (f.section or "").startswith("layout")])
            put("layout.columns.0.weight", "2"); put("layout.columns.1.weight", ""); print(app.document.root["layout"])
            put("layout.columns.0.weight", ""); print(app.document.root["layout"], put("layout.manager", ""))
            app.tk.eval("event generate [focus] <Escape>")
            print(put("layout.manager", "pack"), app.document.root["layout"], [c.get("placement") for c in app.document.root["children"]])
            print([f.label for f in app.rows.values() if (f.section or "").startswith("layout")], S.problems)
            """)
        self.assertEqual(out.split("\n"), [
            "['manager', 'propagate', '列0 weight', '列1 weight', '行0 weight', '行1 weight', '行2 weight']",
            "{'manager': 'grid', 'columns': {'0': {'weight': 2}}}", "{'manager': 'grid'} False",
            "True {'manager': 'pack'} [None, None, None, None]", "['manager', 'propagate'] []", ""])

    def test_add_remove_undo_from_the_keyboard(self):
        out = self.app("""
            def key(*keys):
                for k in keys: app.tk.eval(f"event generate [focus] {k}"); app.update()
            def ids(): return " ".join(n["id"] for _, n in app.document.walk())
            app.tree.focus_force(); app.update(); at(0); app.add("ttk.Entry"); app.update(); print(node()["id"], app.where, node()["placement"])
            key("<Delete>"); print(ids(), app.where); key("<Control-z>"); print(node()["id"]); key("<Control-z>"); print(app.where, app.document.dirty)
            key("<Control-z>"); print(app.status.cget("text")); key("<Control-y>", "<Alt-Up>"); print(node()["id"], node()["placement"])
            key("<Escape>"); print(app.where); key("<Delete>"); print(app.status.cget("text"))
            at(1); pick("options.width"); app.entry.focus_set(); app.update(); key("5", "<Control-z>"); print(repr(app.value.get()), app.where, "entry1" in ids())
            """)
        self.assertEqual(out.split("\n"), [
            "entry1 (1,) {'row': 3, 'column': 0}", "main name_label name_entry ok tabs page1 in1 page2 in2 ()", "entry1", "(0,) False",
            "元に戻すものはありません", "entry1 {'row': 2, 'column': 0}", "()", "ウィンドウ自身は消せません", "'' (1,) True", ""])

    DRAG = """
            def drag(start, x, y):
                app.update(); sx, sy = start; x, y = x // 8, y // 16
                drag.count += 1; sx += drag.count % 2 * 8       # ダブルクリックにならないよう、押す位置をずらす
                app.tk.eval(f"tuitk::inject press 1 {sx // 8} {sy // 16}; tuitk::inject motion {x} {y}"); app.update()
                print(app.status.cget("text")); app.tk.eval(f"tuitk::inject release 1 {x} {y}"); app.update()
            drag.count = 0
            def pos(*where, dx=0, dy=0): w = S.widgets[where]; return w.winfo_rootx() + dx, w.winfo_rooty() + dy
            def cells(): return {c["id"]: cell[:2] for c, cell in zip(app.document.root["children"], tkui.grid_cells(app.document.root["children"]))}
            def order(): return " ".join(c["id"] for c in app.document.root["children"])
            def palette(name): app.palette.master.master.select(1); app.palette.see(name); app.update(); b = app.palette.bbox(name); return app.palette.winfo_rootx() + b[0] + 16, app.palette.winfo_rooty() + b[1]
    """

    def test_drag_in_grid(self):
        data = self.grid(("a", 0, 0), ("b", 1, 0), ("c", 2, 0))
        for child in data["root"]["children"]:
            child["options"] = {"text": child["id"] * 5}
        out = self.app(self.DRAG + """
            drag(pos(0), *pos(1)); print(cells(), app.where)
            app.undo(); drag(pos(2), *pos(0)); print(cells(), app.where, app.document.dirty)
            app.undo(); drag(pos(0), *pos(0, dx=300)); print(cells())
            app.undo(); print(app.document.dirty); drag(pos(0), 0, 0); print(app.document.dirty)
            drag(palette("ttk.Entry"), *pos(1)); print(cells(), node()["class"], app.dragging)
            app.undo(); drag(palette("ttk.Entry"), *pos(2, dy=16)); print(cells())
            """, data)
        self.assertEqual(out.split("\n"), [
            "置く場所: bの下(rに行を挿入)", "{'b': (1, 0), 'c': (3, 0), 'a': (2, 0)} (2,)",
            "置く場所: aの上(rに行を挿入)", "{'a': (1, 0), 'b': (2, 0), 'c': (0, 0)} (2,) True",
            "置く場所: rの0行1列", "{'b': (1, 0), 'c': (2, 0), 'a': (0, 1)}", "False", "ここには置けません", "False",
            "置く場所: bの上(rに行を挿入)", "{'a': (0, 0), 'b': (2, 0), 'c': (3, 0), 'entry1': (1, 0)} ttk.Entry None",
            "置く場所: rの3行0列", "{'a': (0, 0), 'b': (1, 0), 'c': (2, 0), 'entry1': (3, 0)}", ""])

    def test_drag_in_pack_and_into_containers(self):
        data = {"formatVersion": 1, "root": {"id": "r", "class": "tk.Tk", "window": {"geometry": "320x240"}, "layout": {"manager": "pack"}, "children": [
            {"id": n, "class": "ttk.Label", "options": {"text": n * 5}, "placement": {"padx": 8}} for n in "abc"] + [
            {"id": "box", "class": "tk.Frame", "options": {"width": 160, "height": 64}, "layout": {"manager": "place"}}]}}
        out = self.app(self.DRAG + """
            drag(pos(0), *pos(1)); print(order(), node()["placement"]); app.undo()
            drag(pos(2), *pos(0)); print(order()); app.undo(); drag(pos(0), pos(2)[0], pos(3, dy=80)[1]); print(order()); app.undo()
            drag(pos(1), *pos(3, dx=24, dy=16)); print(order(), app.where, node())
            drag(pos(2, 0), *pos(2, 0, dx=16, dy=16)); print(node()["placement"]); drag(palette("ttk.Button"), *pos(2, dx=8, dy=48)); print(app.where, node()["placement"])
            drag(pos(2, 0), *pos(0)); print(order(), node())
            """, data)
        self.assertEqual(out.split("\n"), [
            "置く場所: bの後(r)", "b a c box {'padx': 8}", "置く場所: aの前(r)", "c a b box", "置く場所: rの4番目", "b c box a",
            "置く場所: boxの x=24 y=16", "a c box (2, 0) {'id': 'b', 'class': 'ttk.Label', 'options': {'text': 'bbbbb'}, 'placement': {'x': 24, 'y': 16}}",
            "置く場所: boxの x=32 y=32", "{'x': 32, 'y': 32}", "置く場所: boxの x=8 y=48", "(2, 1) {'x': 8, 'y': 48}",
            "置く場所: aの前(r)", "b a c box {'id': 'b', 'class': 'ttk.Label', 'options': {'text': 'bbbbb'}}", ""])

    def test_every_palette_class_can_be_added(self):
        out = self.app("""
            for _, names in fields.PALETTE:
                for name in names: at(); app.add(name); app.update(); assert node()["class"] == name
            print(S.problems, len(app.document.root["children"])); at(3); app.add("ttk.Frame"); print(app.where, node()["placement"])
            """)
        self.assertEqual(out, "[] 25\n(3, 2) {'text': 'frame3'}\n")

    # ---- イベントと変数 --------------------------------------------------

    def test_events(self):
        out = self.app("""
            def rows(): return [(f.label, app._shown(f)) for f in app.rows.values() if f.kind in ("handler", "sequence")]
            at(2); print(rows()); pick("options.command"); print(app.combo.cget("values"))
            put("options.command", ""); print(node()["options"]); pick("options.command"); print(app.combo.cget("values"))
            print(put("options.command", "on_return")); app.tk.eval("event generate [focus] <Escape>")     # 引数の形が違う
            print([put("options.command", n) for n in ("on_go", "")])
            at(1); print(rows()); print(put("bindings.add", "Return")); app.tk.eval("event generate [focus] <Escape>")
            print(put("bindings.add", "<FocusIn>"), app.properties.selection(), app.editing[-1].label, rows())
            put("bindings.1.handler", "on_return"); print(node()["bindings"]); put("bindings.0.handler", ""); print(rows())
            put("bindings.0.handler", ""); print("bindings" in node(), app.properties.selection()); app.undo(); app.undo(); print(rows())
            at(1); pick("bindings.add"); print(app.combo.cget("values")[:3])
            """)
        self.assertEqual(out.split("\n"), [
            "[('command', 'on_ok'), ('+ bind', '')]", "('', 'on_ok')", "{'text': 'OK'}", "('', 'on_ok')", "False", "[True, True]",
            "[('<Return>', 'on_return'), ('+ bind', '')]", "False",
            "True ('bindings.1.handler',) <FocusIn> [('<Return>', 'on_return'), ('<FocusIn>', 'on_name_entry_focus_in'), ('+ bind', '')]",
            "[{'sequence': '<Return>', 'handler': 'on_return'}, {'sequence': '<FocusIn>', 'handler': 'on_return'}]",
            "[('<FocusIn>', 'on_return'), ('+ bind', '')]", "False ('bindings.add',)",
            "[('<Return>', 'on_return'), ('<FocusIn>', 'on_return'), ('+ bind', '')]", "('', '<KeyRelease>', '<Button-1>')", ""])

    def test_variables(self):
        out = self.app("""
            V = lambda: app.document.variables
            app.variables.selection_set("user"); app.update(); print(app.variable, list(app.rows), app.status.cget("text").split("  ")[0])
            print(put("@variable.name", "person"), app.variable, app.document.node((1,))["options"], app.variables.get_children())
            print(put("@variable.value", "a b"), V()["person"], S.widgets[(1,)].get())
            print(put("@variable.type", "IntVar"), put("@variable.name", "ok")); app.tk.eval("event generate [focus] <Escape>")
            app.select_variable("mode"); app.update(); print(put("@variable.value", "x")); app.tk.eval("event generate [focus] <Escape>")
            put("@variable.value", "7"); put("@variable.type", "StringVar"); print(V()["mode"]); put("@variable.type", "BooleanVar"); print(V()["mode"])
            app.add_variable("DoubleVar"); app.update(); print(app.variable, V()["double_var"], app.left.index("current"))
            app.remove(); print(app.variable, "double_var" in V(), app.where)
            app.select_variable("person"); app.remove(); print("options" in app.document.node((1,)), list(V())); app.undo(); print(app.document.node((1,))["options"])
            at(1); app.update(); print(app.variable, app.variables.selection(), node()["id"])
            put("options.textvariable", fields.NEW_VARIABLE); print(node()["options"], V()["name_entry_text"], app.value.get()); app.undo(); print(node()["options"])
            """)
        self.assertEqual(out.split("\n"), [
            "user ['@variable.name', '@variable.type', '@variable.value'] userを使っている部品: name_entry",
            "True person {'textvariable': {'var': 'person'}} ('mode', 'person')", "True {'type': 'StringVar', 'value': 'a b'} a b",
            "False False", "False", "{'type': 'StringVar', 'value': '7'}", "{'type': 'BooleanVar'}",
            "double_var {'type': 'DoubleVar'} 2", "None False ()", "False ['mode']",
            "{'textvariable': {'var': 'person'}}", "None () name_entry",
            "{'textvariable': {'var': 'name_entry_text'}} {'type': 'StringVar'} name_entry_text", "{'textvariable': {'var': 'person'}}", ""])

    def test_selection_does_not_loop(self):
        out = self.app("""
            for _ in range(3): app.add_variable("IntVar"); app.select((1,)); app.select_variable("user"); app.select((2,))
            app.update(); print(app.variable, app.where, app.tree.selection(), app.variables.selection())
            app.select_variable("mode"); app.update(); print(app.variable, app.where, app.tree.selection())
            app.tree.selection_set("n2"); app.update(); print(app.variable, app.where, "None.id" in app.rows)
            app.select_variable("mode"); pick("@variable.value"); app.value.set("x"); app.tree.selection_set("n1"); app.update()
            print(app.variable, app.where, app.tree.selection(), app.variables.selection())
            """)
        self.assertEqual(out, "None (2,) ('n2',) ()\nmode (2,) ()\nNone (2,) True\nmode (2,) () ('mode',)\n")

    # ---- コード生成 ------------------------------------------------------

    FAKE = """
            import os
            fake = os.path.join(os.path.dirname(path), "fake.py")
            def tkd(code, text):
                with open(fake, "w", encoding="utf-8") as f:
                    f.write(f"import sys\\nsys.stdout.reconfigure(encoding='utf-8')\\nforce = '--force' in sys.argv\\n"
                            f"print({text!r}, force, [a.replace(chr(92), '/').split('/')[-1] for a in sys.argv[1:5]])\\nsys.exit(0 if force else {code})\\n")
            generate.command = lambda: [sys.executable, fake]
            shown = []
            for name in ("showinfo", "showerror", "askyesno"):
                setattr(messagebox, name, lambda t, m, name=name, **k: shown.append((name, m)) or True)
    """

    def test_generate(self):
        out = self.app(self.FAKE + """
            tkd(0, "作成"); app.ask_languages = lambda: ["python", "tcl"]
            put("window.title", "A"); app.generate(); print(app.document.dirty, shown.pop())
            with open(os.path.join(os.path.dirname(path), "screen.tkproj.json"), encoding="utf-8") as f: print(json.load(f))
            app.ask_languages = lambda: 1 / 0
            tkd(2, "手で変更"); app.generate(); print(shown); shown.clear()
            tkd(1, "失敗"); app.generate(); print(shown[0][0])
            """)
        args = "['generate', 'screen.tkproj.json', '--screen', 'screen.tkui.json']"
        self.assertEqual(out.split("\n"), [
            f"False ('showinfo', {'作成 False ' + args!r})",
            "{'formatVersion': 1, 'codegen': {'commentLocale': 'ja', 'python': {}, 'tcl': {}}, 'mainScreen': 'screen.tkui.json', "
            "'screens': ['screen.tkui.json']}",
            f"[('askyesno', {'手で変更 False ' + args + chr(10) * 2 + '手で変えた部分を上書きしますか?'!r}), ('showinfo', {'手で変更 True ' + args!r})]",
            "showerror", ""])

    def test_generate_without_tkd_and_language_dialog(self):
        out = self.app("""
            import os
            os.environ.pop("TKD", None); os.environ["PATH"] = ""; shown = []
            messagebox.showerror = lambda t, m, **k: shown.append(m)
            app.generate(); print("TKD" in shown[0], os.listdir(os.path.dirname(path)).count("screen.tkproj.json"))
            def answer(key):
                app.after(50, lambda: app.tk.eval(f"event generate [focus] {key}")); return app.ask_languages()
            print(answer("<Return>"), answer("<Escape>"))
            """)
        self.assertEqual(out, "True 0\n['python'] []\n")

    def test_go_to_handler(self):
        fake = textwrap.dedent("""
            import os, re, sys
            screen = sys.argv[sys.argv.index("--screen") + 1]
            with open(screen, encoding="utf-8") as f:
                names = sorted(set(re.findall(r'"handler": "(\\w+)"', f.read())))
            base = os.path.join(os.path.dirname(screen), "screen")
            with open(base + ".py", "w") as f:
                f.write("class Screen:\\n" + "".join(f"    def {n}(self):\\n        pass\\n" for n in names))
            with open(base + ".tcl", "w") as f:
                f.write("".join(f"method {n} {{}} {{\\n    puts x\\n}}\\n" for n in names))
            """)
        out = self.app(f"""
            import os
            fake = os.path.join(os.path.dirname(path), "fake.py")
            with open(fake, "w") as f: f.write({fake!r})
            generate.command = lambda: [sys.executable, fake]
            shown = []
            for name in ("showinfo", "showerror"):
                setattr(messagebox, name, lambda t, m, name=name, **k: shown.append((name, m.replace(os.path.dirname(path), "D").replace(os.sep, "/"))))
            app.ask_languages = lambda: ["python", "tcl"]
            asked = []
            app.ask_language = lambda languages: asked.append(languages) or "tcl"
            app.go_to_handler(); print(shown, os.path.exists(fake[:-7] + "screen.tkproj.json"))
            at(2); pick("options.command"); app.go_to_handler(); print(shown.pop(), asked); asked.clear()
            app.language = "python"; at(1); pick("bindings.0.handler"); app.go_to_handler(); print(shown.pop(), asked)
            at(2); put("options.command", ""); pick("options.command"); app.go_to_handler(); print(shown.pop(), node()["options"]["command"])
            app.language = "zig"; app.go_to_handler(); print(shown.pop()[0])
            app.language = None; app.ask_language = lambda languages: None; app.go_to_handler(); print(shown)
            app.jump = os.path.join(os.path.dirname(path), "jump.json"); app.language = "tcl"; app.go_to_handler()
            with open(app.jump, encoding="utf-8") as f: print(json.load(f)["line"])
            print(app.tk.call("winfo", "exists", "."))
            """)
        self.assertEqual(out.split("\n"), [
            "[] False",
            "('showinfo', 'D/screen.tcl\\n2行目') [['python', 'tcl']]",
            "('showinfo', 'D/screen.py\\n5行目') []",
            "('showinfo', 'D/screen.py\\n3行目') {'handler': 'on_ok'}",
            "showerror", "[]", "2", "0", ""])

    def test_targets_and_find_handler(self):
        import generate
        with tempfile.TemporaryDirectory() as d:
            project = os.path.join(d, "p.tkproj.json")
            with open(project, "w") as f:
                json.dump({"codegen": {"python": {"dir": "src"}, "cpp": {"sourceDir": "../c"}, "tcl": {}, "zig": None}}, f)
            got = generate.targets(project, os.path.join(d, "ui", "main_window.tkui.json"))
            self.assertEqual(got, [("python", os.path.join(d, "src", "main_window.py"), "MainWindow"),
                                   ("cpp", os.path.join(os.path.dirname(d), "c", "main_window.cpp"), "MainWindow"),
                                   ("tcl", os.path.join(d, "ui", "main_window.tcl"), "MainWindow")])
        self.assertEqual([generate.class_name(n) for n in ("a-b_c", "2nd", "__")], ["ABC", "Ui2nd", "MainWindow"])
        find = generate.find_handler
        self.assertEqual(find("x\n    def on_a (self,\n            e):  # c\n        pass\n", "python", "on_a", "A"), 4)
        self.assertEqual(find("def on_ab(self):\n    pass", "python", "on_a", "A"), None)
        self.assertEqual(find("void A::on_a()\n{\n    body;\n}", "cpp", "on_a", "A"), 3)
        self.assertEqual(find("void B::on_a() {}\nvoid A::on_a() {", "cpp", "on_a", "A"), 2)
        self.assertEqual(find("    pub fn on_a(self: *A) void {\n        _ = self;\n", "zig", "on_a", "A"), 2)
        self.assertEqual(find("method on_a {} {\n    x\n}", "tcl", "on_a", "A"), 2)

    def test_vim_plugin(self):
        vim = shutil.which("vim")
        if not vim:
            self.skipTest("vimがありません")
        with tempfile.TemporaryDirectory() as d:
            with open(os.path.join(d, "a.py"), "w") as f:
                f.write("class A:\n    def on_ok(self):\n        pass\n")
            with open(os.path.join(d, "j.json"), "w") as f:
                json.dump({"file": os.path.join(d, "a.py"), "line": 3}, f)
            plugin = os.path.join(DESIGNER, "vim")
            out = os.path.join(d, "out")
            subprocess.run([vim, "-Nu", "NONE", "-i", "NONE", "-es", "-c", "set rtp^=" + plugin.replace(" ", "\\ "),
                            "-c", "runtime plugin/tkdesign.vim", "-c", "let g:tkdesign_language = 'tcl'",
                            "-c", "call tkdesign#finish({'buffer': -1, 'window': win_getid(), 'jump': 'j.json'})",
                            "-c", "call writefile([string([exists(':TkDesign'), expand('%:t'), line('.'), col('.'), "
                            "filereadable('j.json'), tkdesign#command('x.tkui.json', 'j')[-5:]])], 'out')", "-c", "qa!"],
                           cwd=d, timeout=20, stdin=subprocess.DEVNULL, capture_output=True)
            with open(out) as f:
                self.assertEqual(f.read(), "[2, 'a.py', 3, 12, 0, ['--jump', 'j', '--language', 'tcl', 'x.tkui.json']]\n")

    def test_find_project(self):
        import generate
        with tempfile.TemporaryDirectory() as d:
            os.makedirs(os.path.join(d, "ui", "a"))
            screen = os.path.join(d, "ui", "a", "x.tkui.json")
            self.assertIsNone(generate.find_project(screen))
            for name, text in (("bad", "{"), ("other", '{"screens": ["ui/x.tkui.json"]}'), ("this", '{"screens": ["ui/a/x.tkui.json"]}')):
                with open(os.path.join(d, name + ".tkproj.json"), "w") as f:
                    f.write(text)
            self.assertEqual(generate.find_project(screen), os.path.join(d, "this.tkproj.json"))

    def test_command_line(self):
        env = dict(os.environ, PYTHONPATH=PACKAGE, TUITK_BACKEND="headless", PYTHONIOENCODING="utf-8")
        for args, code, word in ((["none.json"], 1, "none.json"), (["-h"], 0, "--jump"), (["a", "b"], 2, "tkui.json"),
                                 (["--jump"], 2, "tkui.json"), (["--language", "c", "a"], 2, "tkui.json"),
                                 (["--jump", "j", "--language", "zig", "none.json"], 1, "none.json")):
            p = subprocess.run([sys.executable, "-m", "tuitkinter", DESIGNER, *args], env=env, capture_output=True,
                               encoding="utf-8", timeout=20, stdin=subprocess.DEVNULL)
            self.assertEqual(p.returncode, code)
            self.assertIn(word, p.stdout + p.stderr)


if __name__ == "__main__":
    unittest.main()
