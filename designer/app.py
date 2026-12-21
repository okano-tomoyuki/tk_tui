"""デザイナーの画面。左に部品の木、中央に編集画面、右に属性を並べる。"""
import os
import tkinter as tk
from tkinter import filedialog, messagebox, ttk

import fields
from surface import Surface
from tkui import LAYOUT_CLASSES, Document, TkuiError, can_have_children, container_kind


class App(tk.Tk):
    def __init__(self, path=None):
        super().__init__()
        self.document = None
        self.where = ()
        self.editing = None         # (場所, Field)。入力欄が表している属性
        self.rows = {}              # 属性の一覧の項目 → Field
        self.show_all = tk.BooleanVar(self, False)
        self._menu()
        self._widgets()
        self.protocol("WM_DELETE_WINDOW", self.quit_app)
        for key, command in (("<Control-s>", self.save), ("<Control-o>", self.ask_open), ("<Control-q>", self.quit_app),
                             ("<Control-z>", self.undo), ("<Control-y>", self.redo), ("<Alt-Up>", lambda: self.nudge(0, -1)),
                             ("<Alt-Down>", lambda: self.nudge(0, 1)), ("<Alt-Left>", lambda: self.nudge(-1, 0)),
                             ("<Alt-Right>", lambda: self.nudge(1, 0))):
            self.bind_all(key, lambda e, command=command: (command(), "break")[1])
        self._refresh_title()
        if path:
            self.open(path)
        self.tree.focus_set()

    # ---- 画面 ------------------------------------------------------------

    def _menu(self):
        bar = tk.Menu(self)
        file = tk.Menu(bar, tearoff=0)
        file.add_command(label="開く...", accelerator="Ctrl+O", command=self.ask_open)
        file.add_command(label="保存", accelerator="Ctrl+S", command=self.save)
        file.add_separator()
        file.add_command(label="終了", accelerator="Ctrl+Q", command=self.quit_app)
        edit = tk.Menu(bar, tearoff=0)
        edit.add_command(label="元に戻す", accelerator="Ctrl+Z", command=self.undo)
        edit.add_command(label="やり直す", accelerator="Ctrl+Y", command=self.redo)
        edit.add_separator()
        edit.add_command(label="削除", accelerator="Delete", command=self.remove)
        edit.add_separator()
        for label, key, dx, dy in (("上へ", "Alt+↑", 0, -1), ("下へ", "Alt+↓", 0, 1), ("左へ", "Alt+←", -1, 0), ("右へ", "Alt+→", 1, 0)):
            edit.add_command(label=label, accelerator=key, command=lambda dx=dx, dy=dy: self.nudge(dx, dy))
        add = tk.Menu(bar, tearoff=0)
        for title, names in fields.PALETTE:
            group = tk.Menu(add, tearoff=0)
            for name in names:
                group.add_command(label=name, command=lambda name=name: self.add(name))
            add.add_cascade(label=title, menu=group)
        view = tk.Menu(bar, tearoff=0)
        view.add_checkbutton(label="すべてのオプション", variable=self.show_all, command=self._fill_properties)
        bar.add_cascade(label="ファイル", menu=file)
        bar.add_cascade(label="編集", menu=edit)
        bar.add_cascade(label="追加", menu=add)
        bar.add_cascade(label="表示", menu=view)
        self.configure(menu=bar)

    def _widgets(self):
        panes = ttk.PanedWindow(self, orient="horizontal")
        left = ttk.Notebook(panes)
        self.tree = self._treeview(left, show="tree")
        self.tree.column("#0", width=160)
        self.tree.bind("<<TreeviewSelect>>", self._tree_selected)
        self.tree.bind("<Delete>", lambda e: self.remove())
        self.tree.bind("<Escape>", lambda e: self.where and self.select(self.where[:-1]))
        self.palette = self._treeview(left, show="tree")
        self.palette.column("#0", width=160)
        for title, names in fields.PALETTE:
            group = self.palette.insert("", "end", text=title, open=True)
            for name in names:
                self.palette.insert(group, "end", iid=name, text=name)
        self.palette.bind("<Return>", lambda e: self.add(self.palette.focus()))
        self.palette.bind("<Double-Button-1>", lambda e: self.add(self.palette.identify_row(e.y)))
        self.palette.bind("<Button-1>", self._palette_press)
        self.palette.bind("<B1-Motion>", self._palette_drag)
        self.palette.bind("<ButtonRelease-1>", self._palette_release)
        self.dragging = None        # 部品の一覧からドラッグしているクラス
        left.add(self.tree.master, text="構成")
        left.add(self.palette.master, text="部品")
        self.surface = Surface(panes)
        self.surface.bind("<<Select>>", self._surface_selected)
        self.surface.bind("<<Drag>>", self._dragged)
        self.surface.bind("<<Drop>>", self._dropped)
        self.surface.bind("<<Open>>", lambda e: self._open_property())
        right = ttk.Frame(panes)
        self.properties = self._treeview(right, columns=("value",), show="tree headings")
        self.properties.heading("#0", text="属性")
        self.properties.heading("value", text="値")
        self.properties.column("#0", width=136)
        self.properties.column("value", width=128)
        self.properties.bind("<<TreeviewSelect>>", self._property_selected)
        self.properties.bind("<Return>", lambda e: self._focus_editor())
        self.properties.bind("<Double-Button-1>", lambda e: self._focus_editor())
        self.editor = ttk.Frame(right)      # 一覧の後に作る(Tabで移る順になる)
        self.editor.pack(side="bottom", fill="x", before=self.properties.master)
        self.name = ttk.Label(self.editor)
        self.name.grid(row=0, column=0, sticky="w")
        self.hint = ttk.Label(self.editor, wraplength=264)
        self.hint.grid(row=2, column=0, sticky="w")
        self.editor.columnconfigure(0, weight=1)
        self.value = tk.StringVar(self)
        self.entry = ttk.Entry(self.editor, textvariable=self.value)
        self.combo = ttk.Combobox(self.editor, textvariable=self.value)
        for widget in (self.entry, self.combo):
            widget.bind("<Return>", self._return)
            widget.bind("<Escape>", self._cancel)
        self.combo.bind("<<ComboboxSelected>>", lambda e: self.commit())
        panes.add(left)
        panes.add(self.surface, weight=1)
        panes.add(right)
        self.status = ttk.Label(self, anchor="w")
        self.status.pack(side="bottom", fill="x")
        panes.pack(fill="both", expand=True)

    def _treeview(self, master, **options):
        frame = ttk.Frame(master)
        if not isinstance(master, ttk.Notebook):
            frame.pack(fill="both", expand=True)
        tree = ttk.Treeview(frame, selectmode="browse", height=5, **options)
        bar = ttk.Scrollbar(frame, command=tree.yview, takefocus=0)
        tree.configure(yscrollcommand=bar.set)
        bar.pack(side="right", fill="y")
        tree.pack(side="left", fill="both", expand=True)
        return tree

    def _refresh_title(self):
        if self.document:
            name = ("*" if self.document.dirty else "") + os.path.basename(self.document.path)
            self.title(name + " - tkdesign")
        else:
            self.title("tkdesign")

    def message(self, text):
        self.status.configure(text=text)

    # ---- ファイル --------------------------------------------------------

    def open(self, path):
        try:
            document = Document(path)
        except TkuiError as e:
            messagebox.showerror("開く", f"{path}\n{e}", parent=self)
            return False
        self.document = document
        self._reload(())
        return True

    def ask_open(self):
        if not self._confirm_discard():
            return
        path = filedialog.askopenfilename(parent=self, title="画面定義を開く", filetypes=[
            ("画面定義", "*.tkui.json"), ("すべて", "*")])
        if path:
            self.open(path)

    def save(self):
        if not self.document or not self.commit():
            return False
        if self.document.changed_on_disk() and not messagebox.askyesno(
                "保存", "ファイルが、ほかのプログラムで変更されています。上書きしますか?", icon="warning", default="no", parent=self):
            return False
        try:
            self.document.save()
        except TkuiError as e:
            messagebox.showerror("保存", str(e), parent=self)
            return False
        self._refresh_title()
        self.message("保存しました")
        return True

    def _confirm_discard(self):
        """続けてよければTrue。保存していない変更があれば尋ねる"""
        if not self.document or not self.commit():
            return not self.document
        if not self.document.dirty:
            return True
        answer = messagebox.askyesnocancel("tkdesign", "変更を保存しますか?", parent=self)
        return self.save() if answer else answer is False

    def quit_app(self):
        if self._confirm_discard():
            self.destroy()

    # ---- 構造の変更 ------------------------------------------------------

    def _reload(self, where):
        """画面定義が変わった後に、表示をすべて作り直す"""
        self.where, self.editing, self.rows = where, None, {}
        self.surface.selected = where
        self.surface.load(self.document)
        self._fill_tree()
        self.select(where)
        self._refresh_title()

    def _change(self, operation, *args, **options):
        """画面定義を変える操作を行い、返された場所を選ぶ。できなければ理由を出す"""
        if not self.document or not self.commit():
            return False
        try:
            where = operation(*args, **options)
        except TkuiError as e:
            self.message(str(e))
            return False
        if where is not None:
            self._reload(where)
        return where is not None

    def add(self, class_name):
        """選んでいる入れ物の最後に足す。入れ物でなければ、その部品のすぐ後に足す"""
        if "." not in class_name or not self.document:
            return
        if can_have_children(self.document.node(self.where)) or not self.where:
            self._change(self.document.add, self.where, class_name)
        else:
            self._change(self.document.add, self.where[:-1], class_name, self.where[-1] + 1)

    def remove(self):
        if self.document:
            self._change(self.document.remove, self.where)

    def nudge(self, dx, dy):
        if self.document:
            self._change(lambda: self.document.nudge(self.where, dx, dy))

    def undo(self):
        if self._drop_input():
            return
        if self.document and not self._change(self.document.undo):
            self.message("元に戻すものはありません")

    def redo(self):
        if self._drop_input():
            return
        if self.document and not self._change(self.document.redo):
            self.message("やり直すものはありません")

    def _drop_input(self):
        """まだ決めていない入力があれば、それだけを取り消す"""
        if self.editing and self.value.get() != fields.show(self._value(self.editing[1])):
            self.value.set(fields.show(self._value(self.editing[1])))
            return True
        return False

    def _surface_selected(self, event):
        self.select(self.surface.selected)
        if self.surface.selected != self.where:     # 入力が正しくないので移れなかった
            self.surface.select(self.where)

    def _dragged(self, event):
        target = self.surface.target
        self.message(f"置く場所: {target.text}" if target else "ここには置けません")

    def _dropped(self, event):
        target = self.surface.target
        if self.dragging:
            self._change(self.document.add, target.where, self.dragging, target.index, target.placement, target.row)
        else:
            self._change(self.document.move, self.where, target.where, target.index, target.placement, target.row)

    def _palette_press(self, event):
        name = self.palette.identify_row(event.y)
        self.dragging = name if "." in name and self.document else None

    def _palette_drag(self, event):
        if self.dragging:
            self.surface.drag(event.x_root, event.y_root)

    def _palette_release(self, event):
        if self.dragging and self.surface.target:
            self._dropped(event)
        self.surface.end_drag()
        self.dragging = None

    # ---- 選択 ------------------------------------------------------------

    def _fill_tree(self):
        self.tree.delete(*self.tree.get_children())
        for where, node in self.document.walk():
            self.tree.insert(self._item(where[:-1]) if where else "", "end", iid=self._item(where), open=True,
                             text=self._label(node))

    @staticmethod
    def _label(node):
        return f"{node['id']} <{node['class'].split('.')[-1]}>"

    @staticmethod
    def _item(where):
        return "n" + ".".join(map(str, where))

    def _tree_selected(self, event):
        for item in self.tree.selection():
            self.select(tuple(int(i) for i in item[1:].split(".") if i))

    def select(self, where):
        if self.editing and where != self.where and not self.commit():
            where = self.where      # 入力が正しくなるまで、ほかへ移らない
        changed = where != self.where or not self.rows
        self.where = self.document.where = where
        item = self._item(where)
        if self.tree.selection() != (item,):
            self.tree.selection_set(item)
            self.tree.focus(item)
        self.tree.see(item)
        self.surface.select(where)
        if changed:
            self._fill_properties()
            self._show_problems()

    def _show_problems(self):
        problems = self.surface.problems
        here = [text for where, text in problems if where == self.where]
        if here:
            self.message("問題: " + " / ".join(here))
        elif problems:
            self.message(f"問題が{len(problems)}件あります: {self.document.node(problems[0][0])['id']}: {problems[0][1]}")
        else:
            self.message("Tab: 移動  Enter: 値の編集  Delete: 削除  Alt+矢印: 動かす  Ctrl+Z: 元に戻す  Ctrl+S: 保存  F10: メニュー")

    # ---- 属性 ------------------------------------------------------------

    def _sections(self):
        """(見出し, Fieldの一覧)の組"""
        node, parent = self.document.node(self.where), self.document.parent(self.where)
        yield "基本", [fields.Field(None, "id", "id"), fields.Field(None, "class", "fixed")]
        if node["class"] in ("tk.Tk", "tk.Toplevel"):
            yield "ウィンドウ", fields.WINDOW
        known = fields.options_of(self, node["class"])
        used = node.get("options", {})
        names = [n for n in fields.COMMON.get(node["class"], known) if n in known]
        if self.show_all.get():
            names += sorted(n for n in known if n not in names)
        names += [n for n in used if n not in names]
        options = [known.get(n) or fields.Field("options", n, "fixed") for n in names]
        yield "オプション", [f for f in options if f.kind != "callback" or f.name in used]
        if node["class"] in LAYOUT_CLASSES:
            yield "子の並べ方", fields.layout_fields(node, self.show_all.get())
        kind = parent and container_kind(parent)
        if kind:
            yield f"配置 ({kind})", fields.PLACEMENT[kind]

    def _value(self, field):
        value = self.document.node(self.where)
        for key in field.section.split(".") if field.section else ():
            value = value.get(key, {})
        return value.get(field.name)

    def _open_property(self):
        """ダブルクリックしたら、よく変える属性の入力に移る"""
        for item in ("options.text", "window.title", "options.textvariable", "None.id"):
            if item in self.rows:
                self.properties.selection_set(item)
                self.properties.focus(item)
                self.properties.see(item)
                self._edit(self.rows[item])
                self._focus_editor()
                return

    def _fill_properties(self):
        """属性の一覧を作り直す。選んでいる行はなるべく保つ"""
        if not self.document:
            return
        tree = self.properties
        current = tree.selection()
        tree.delete(*tree.get_children())
        self.rows = {}
        for title, items in self._sections():
            section = tree.insert("", "end", iid="s" + title.split()[0], text=title, open=True)
            for field in items:
                item = f"{field.section}.{field.name}"
                self.rows[item] = field
                tree.insert(section, "end", iid=item, text=field.label, values=(self._text(field),))
        item = current[0] if current and current[0] in self.rows else "None.id"
        tree.selection_set(item)
        tree.focus(item)
        tree.see(item)
        self._edit(self.rows[item])

    def _text(self, field):
        value = self._value(field)
        return fields.show(value) if value is not None else f"({field.default})" if field.default else ""

    def _property_selected(self, event):
        selection = self.properties.selection()
        if not selection:
            return
        field = self.rows.get(selection[0])
        if self.editing and self.editing != (self.where, field) and not self.commit():
            self.properties.selection_set(f"{self.editing[1].section}.{self.editing[1].name}")
            return
        self._edit(field)

    def _edit(self, field):
        """入力欄に属性を出す。値を変えられない行(見出しなど)では隠す"""
        if self.editing == (self.where, field):
            return
        self.entry.grid_remove()
        self.combo.grid_remove()
        self.name.configure(text=field.label if field else "")
        self.hint.configure(text="")
        if field is None or field.kind in ("fixed", "callback"):
            self.editing = None
            if field and field.name != "class":
                self.hint.configure(text="この項目の編集には、まだ対応していません")
            return
        self.editing = self.where, field
        self.value.set(fields.show(self._value(field)))
        values = field.values
        if field.kind == "boolean":
            values = "true", "false"
        elif field.kind == "variable":
            values = [n for n, v in self.document.variables.items() if v.get("type") in field.values]
        if field.kind in ("boolean", "variable", "enum", "manager"):
            self.combo.configure(values=(() if field.kind == "manager" else ("",)) + tuple(values))
            self.combo.grid(row=1, column=0, sticky="ew")
        else:
            self.entry.grid(row=1, column=0, sticky="ew")
            self.entry.icursor("end")
        self.hint.configure(text=f"空なら既定値: {field.default}" if field.default else "")

    def _focus_editor(self):
        if self.editing:
            (self.combo if self.combo.winfo_ismapped() else self.entry).focus_set()

    def _return(self, event):
        if self.commit():
            self.properties.focus_set()
        return "break"

    def _cancel(self, event):
        self.value.set(fields.show(self._value(self.editing[1])))
        self.properties.focus_set()
        return "break"

    def commit(self):
        """入力欄の値を画面定義に書く。値が正しくなければ理由を出し、Falseを返す"""
        if not self.editing:
            return True
        where, field = self.editing
        text = self.value.get()
        if text == fields.show(self._value(field)):
            return True
        try:
            value = self._parse(where, field, text)
        except ValueError as e:
            self.hint.configure(text=str(e))
            self.message(f"{field.label}: {e}")
            self._focus_editor()
            return False
        self.document.set(where, field.section, field.name, value)
        self.value.set(fields.show(value))
        self.properties.set(f"{field.section}.{field.name}", "value", self._text(field))
        self.hint.configure(text=f"空なら既定値: {field.default}" if field.default else "")
        if field.name == "id":
            self.tree.item(self._item(where), text=self._label(self.document.node(where)))
        self.surface.load(self.document)
        if field.section != "options":      # 行や列の数が変わると、並べ方の項目も変わる
            self._fill_properties()
        self._refresh_title()
        self._show_problems()
        return True

    def _parse(self, where, field, text):
        if field.kind == "id":
            problem = fields.check_id(self.document, where, text)
            if problem:
                raise ValueError(problem)
            return text
        if field.kind == "variable" and text.strip() and text.strip() not in self.document.variables:
            raise ValueError(f"変数{text.strip()}がありません")
        return fields.parse(field, text)
