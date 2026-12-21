"""デザイナー(designer/)のテスト。make python-testで実行する。"""
import json
import os
import subprocess
import sys
import tempfile
import textwrap
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
DESIGNER = os.path.join(os.path.dirname(HERE), "designer")
PACKAGE = os.environ.get("TKTUI_PACKAGE", os.path.join(os.path.dirname(HERE), "build", "python"))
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
import fields, tkui
from app import App
path = {path!r}
app = App(path); app.update()
S = app.surface
def lines(): return app.tk.splitlist(app.tk.call("tktui::screen"))
def click(w, dx=0, dy=0):
    x, y = (w.winfo_rootx() + dx) // 8, (w.winfo_rooty() + dy) // 16
    app.tk.eval(f"tktui::inject press 1 {{x}} {{y}}; tktui::inject release 1 {{x}} {{y}}"); app.update()
def pick(name): app.properties.selection_set(name); app.update()
def put(name, text): pick(name); app.value.set(text); ok = app.commit(); app.update(); return ok
def node(): return app.document.node(app.where)
def at(*where): app.select(where); app.update()
def saved():
    with open(path, encoding="utf-8") as f: return json.load(f)
'''


class DesignerTest(unittest.TestCase):
    def app(self, code, data=SAMPLE, text=None):
        """見本を開いたデザイナーの中でcodeを実行し、標準出力を返す"""
        with tempfile.TemporaryDirectory() as d:
            path = os.path.join(d, "screen.tkui.json")
            with open(path, "w", encoding="utf-8", newline="") as f:
                f.write(tkui.serialize(data) if text is None else text)
            script = os.path.join(d, "run.py")
            with open(script, "w", encoding="utf-8") as f:
                f.write(HELPERS.format(designer=DESIGNER, path=path) + textwrap.dedent(code))
            env = dict(os.environ, PYTHONPATH=PACKAGE, TKTUI_BACKEND="headless", TKTUI_SIZE="110x36",
                       PYTHONIOENCODING="utf-8")
            p = subprocess.run([sys.executable, "-m", "tktuiinter", "--pixels", "8x16", script], env=env,
                               capture_output=True, encoding="utf-8", timeout=60, stdin=subprocess.DEVNULL)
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
            marks = [S.canvas.coords(i) for i in S.canvas.find_withtag("mark")]; w = S.widgets[app.where]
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

    def test_bad_value_keeps_the_place(self):
        out = self.app("""
            at(0); pick("placement.row"); app.value.set("x"); click(S.widgets[(1,)])
            print(app.where, app.editing[1].name, app.tree.selection(), app.properties.selection())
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
            at(2); print("options.command" in app.rows); pick("options.command"); print(app.editing)
            """)
        self.assertEqual(out, "('', 'user')\nFalse\n{'textvariable': {'var': 'user'}}\n"
                              "True ('options.justify',) True False\nTrue\nNone\n")

    def test_command_line(self):
        env = dict(os.environ, PYTHONPATH=PACKAGE, TKTUI_BACKEND="headless", PYTHONIOENCODING="utf-8")
        for args, code, word in ((["none.json"], 1, "none.json"), (["-h"], 0, "tkui.json"), (["a", "b"], 2, "tkui.json")):
            p = subprocess.run([sys.executable, "-m", "tktuiinter", DESIGNER, *args], env=env, capture_output=True,
                               encoding="utf-8", timeout=60, stdin=subprocess.DEVNULL)
            self.assertEqual(p.returncode, code)
            self.assertIn(word, p.stdout + p.stderr)


if __name__ == "__main__":
    unittest.main()
