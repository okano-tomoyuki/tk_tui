"""デザイナーの画面。左に部品の木、中央に編集画面、右に属性を並べる。"""
import json
import os
import tkinter as tk
from tkinter import filedialog, messagebox, ttk

import fields
import generate
from surface import Surface
from tkui import LAYOUT_CLASSES, Document, TkuiError, can_have_children, container_kind


class App(tk.Tk):
    def __init__(self, path=None, jump=None, language=None):
        super().__init__()
        # 端末いっぱいに開く(tuitkでも、Windowsのtkinterでも'zoomed'。X11のTkは属性で指定する)
        try:
            self.state("zoomed")
        except tk.TclError:
            self.attributes("-zoomed", 1)
        self.jump = jump            # 処理へ移るとき、場所を書くファイル(Vimから開いたとき)
        self.language = language    # 処理を探す言語。Noneなら、いくつもあるときに尋ねる
        self.document = None
        self.where = ()
        self.variable = None        # 変数を選んでいるときは、その名前
        self.editing = None         # (場所, 変数, Field)。入力欄が表している属性
        self.drawing = False        # 編集画面を作り直している間。この間に届く選択の通知は、古い状態のものなので使わない
        self.rows = {}              # 属性の一覧の項目 → Field
        self.show_all = tk.BooleanVar(self, False)
        self._menu()
        self._widgets()
        self.protocol("WM_DELETE_WINDOW", self.quit_app)
        for key, command in (("<Control-s>", self.save), ("<Control-o>", self.ask_open), ("<Control-q>", self.quit_app),
                             ("<Control-g>", self.generate), ("<F4>", self.go_to_handler),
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
        file.add_command(label="コードを生成", accelerator="Ctrl+G", command=self.generate)
        file.add_command(label="処理のコードへ移動", accelerator="F4", command=self.go_to_handler)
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
        add.add_separator()
        group = tk.Menu(add, tearoff=0)
        for kind in fields.ALL_VARIABLES:
            group.add_command(label=kind, command=lambda kind=kind: self.add_variable(kind))
        add.add_cascade(label="変数", menu=group)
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
        self.variables = self._treeview(left, show="tree")
        self.variables.column("#0", width=160)
        self.variables.bind("<<TreeviewSelect>>", self._variable_selected)
        self.variables.bind("<Delete>", lambda e: self.remove())
        left.add(self.variables.master, text="変数")
        self.left = left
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

    def _draw(self, operation, argument):
        self.drawing = True
        try:
            operation(argument)
        finally:
            self.drawing = False

    # ---- 構造の変更 ------------------------------------------------------

    def _reload(self, where):
        """画面定義が変わった後に、表示をすべて作り直す"""
        variable = self.variable if self.variable in self.document.variables else None
        self.where, self.editing, self.rows = where, None, {}
        self.surface.selected = where
        self._draw(self.surface.load, self.document)
        self._fill_tree()
        self._fill_variables()
        self.select(where)
        if variable:
            self.select_variable(variable)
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
        if self.document and self.variable:
            self._change(lambda: self.document.remove_variable(self.variable) or self.where)
        elif self.document:
            self._change(self.document.remove, self.where)

    def add_variable(self, kind):
        def operation():
            self.variable = self.document.add_variable(kind)
            return self.where
        if self._change(operation):
            self.left.select(self.variables.master)

    def nudge(self, dx, dy):
        if self.document and not self.variable:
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
        if self.editing and self.value.get() != self._shown(self.editing[-1]):
            self.value.set(self._shown(self.editing[-1]))
            return True
        return False

    def _surface_selected(self, event):
        self.select(self.surface.selected)
        if self.surface.selected != self.where:     # 入力が正しくないので移れなかった
            self._draw(self.surface.select, self.where)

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
        # 変数を選んでいる間、木の選択は空にしてある。今の状態と同じなら、自分で選び直したときの通知なので何もしない
        for item in () if self.drawing else self.tree.selection():
            where = tuple(int(i) for i in item[1:].split(".") if i)
            if where != self.where or self.variable:
                self.select(where)

    def _fill_variables(self):
        self.variables.delete(*self.variables.get_children())
        for name in self.document.sorted_variables():
            self.variables.insert("", "end", iid=name, text=f"{name} <{self.document.variables[name].get('type')}>")

    def _variable_selected(self, event):
        for name in () if self.drawing else self.variables.selection():
            if name != self.variable:
                self.select_variable(name)

    def select_variable(self, name):
        """変数を選ぶ。右の一覧に変数の属性が出る"""
        if self.variable != name and not self.commit():
            self.variables.selection_set(self.variable or ())
            return
        self.variable = name
        self.tree.selection_set(())
        if self.variables.selection() != (name,):
            self.variables.selection_set(name)
            self.variables.focus(name)
        self.variables.see(name)
        self._fill_properties()
        users = [self.document.node(where)["id"] for where, _ in self.document.references(name)]
        self.message(f"{name}を使っている部品: {' '.join(users) or 'なし'}  Delete: 変数を削除")

    def select(self, where):
        if self.editing and (where != self.where or self.variable) and not self.commit():
            if self.variable:
                self.tree.selection_set(())
                return              # 入力が正しくなるまで、ほかへ移らない
            where = self.where
        changed = where != self.where or not self.rows or self.variable
        if self.variable:
            self.variable = None
            self.variables.selection_set(())
        self.where = self.document.where = where
        item = self._item(where)
        if self.tree.selection() != (item,):
            self.tree.selection_set(item)
            self.tree.focus(item)
        self.tree.see(item)
        if changed:
            self._fill_properties()
            self._show_problems()
        self._draw(self.surface.select, where)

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
        if self.variable:
            yield "変数", fields.VARIABLE
            return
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
        yield "オプション", [f for f in options if f.kind != "handler" and (f.kind != "callback" or f.name in used)]
        yield "イベント", fields.event_fields(node, known)
        if node["class"] in LAYOUT_CLASSES:
            yield "子の並べ方", fields.layout_fields(node, self.show_all.get())
        kind = parent and container_kind(parent)
        if kind:
            yield f"配置 ({kind})", fields.PLACEMENT[kind]

    def _value(self, field):
        if field.section == "@variable":
            return self.variable if field.name == "name" else self.document.variables[self.variable].get(field.name)
        if field.kind == "sequence":
            return None
        value = self.document.node(self.where)
        for key in field.section.split(".") if field.section else ():
            value = value[int(key)] if isinstance(value, list) else value.get(key, {})
        return value.get(field.name)

    def _shown(self, field):
        return fields.show(self._value(field))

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
        item = current[0] if current and current[0] in self.rows else next(iter(self.rows))
        tree.selection_set(item)
        tree.focus(item)
        tree.see(item)
        self._edit(self.rows[item])

    def _text(self, field):
        if field.kind in ("handler", "sequence"):
            return self._shown(field)
        value = self._value(field)
        return fields.show(value) if value is not None else f"({field.default})" if field.default else ""

    def _property_selected(self, event):
        selection = self.properties.selection()
        if not selection or self.drawing:
            return
        field = self.rows.get(selection[0])
        if self.editing and self.editing != (self.where, self.variable, field) and not self.commit():
            self.properties.selection_set(self._row(self.editing[-1]))
            return
        self._edit(field)

    def _edit(self, field):
        """入力欄に属性を出す。値を変えられない行(見出しなど)では隠す"""
        if self.editing == (self.where, self.variable, field):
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
        self.editing = self.where, self.variable, field
        self.value.set(self._shown(field))
        values = field.values
        if field.kind == "boolean":
            values = "true", "false"
        elif field.kind == "variable":
            values = [n for n in self.document.sorted_variables()
                      if self.document.variables[n].get("type") in field.values] + [fields.NEW_VARIABLE]
        elif field.kind == "handler":
            wanted = self._signature(field)
            values = ([] if self._value(field) else [self.document.handler_name(self.where)]) + [
                n for n, form in self.document.handlers().items() if form == wanted]
        elif field.kind == "variable value" and self.document.variables[self.variable].get("type") == "BooleanVar":
            values = "true", "false"
        if values or field.kind in ("enum", "sequence"):
            self.combo.configure(values=(() if field.kind == "choice" else ("",)) + tuple(values))
            self.combo.grid(row=1, column=0, sticky="ew")
        else:
            self.entry.grid(row=1, column=0, sticky="ew")
            self.entry.icursor("end")
        self._hint(field)

    def _hint(self, field):
        self.hint.configure(text={"handler": "呼び出す処理の名前。空なら使わない。F4: 処理のコードへ移動", "sequence": "足すイベント(<Return>など)"}.get(
            field.kind, f"空なら既定値: {field.default}" if field.default else ""))

    @staticmethod
    def _signature(field):
        return "event" if field.section != "options" else field.default or "none"

    @staticmethod
    def _row(field):
        return f"{field.section}.{field.name}"

    def _focus_editor(self):
        if self.editing:
            (self.combo if self.combo.winfo_ismapped() else self.entry).focus_set()

    def _return(self, event):
        if self.commit():
            self.properties.focus_set()
        return "break"

    def _cancel(self, event):
        self.value.set(self._shown(self.editing[-1]))
        self.properties.focus_set()
        return "break"

    def commit(self):
        """入力欄の値を画面定義に書く。値が正しくなければ理由を出し、Falseを返す"""
        if not self.editing:
            return True
        where, _, field = self.editing
        text = self.value.get()
        if text == self._shown(field):
            return True
        try:
            value = self._parse(where, field, text)
        except ValueError as e:
            self.hint.configure(text=str(e))
            self.message(f"{field.label}: {e}")
            self._focus_editor()
            return False
        row = self._write(where, field, value)
        self.value.set(self._shown(field))
        self._draw(self.surface.load, self.document)
        if row or field.section != "options":   # 属性の数や並びが変わる
            self._fill_properties()
            if row:
                self.properties.selection_set(row)
                self.properties.focus(row)
                self.properties.see(row)
        else:
            self.properties.set(self._row(field), "value", self._text(field))
        self._hint(field)
        self._refresh_title()
        self._show_problems()
        return True

    def _parse(self, where, field, text):
        """入力を値にする。使えない値ならValueError"""
        problem = None
        if field.kind == "id":
            problem = fields.check_id(self.document, where, text)
        elif field.kind == "variable name":
            problem = fields.check_variable(self.document, self.variable, text)
        elif field.kind == "handler" and text.strip():
            problem = fields.check_handler(self.document, text.strip(), self._signature(field), self._shown(field))
        if problem:
            raise ValueError(problem)
        if field.kind in ("id", "variable name"):
            return text
        if field.kind == "variable" and text == fields.NEW_VARIABLE:
            return text
        if field.kind == "variable" and text.strip() and text.strip() not in self.document.variables:
            raise ValueError(f"変数{text.strip()}がありません")
        if field.kind == "variable value":
            kind = fields.VALUE_KINDS.get(self.document.variables[self.variable].get("type"), "string")
            return fields.parse(fields.Field(None, "", kind), text)
        value = fields.parse(field, text)
        if field.section == "@variable":        # 型。使っている部品が受け付けるものに限る
            for place, option in self.document.references(self.variable):
                node = self.document.node(place)
                known = fields.options_of(self, node["class"]).get(option)
                if known and value not in known.values:
                    raise ValueError(f"{node['id']}の{option}が使っているので、{' '.join(known.values)} だけです")
        return value

    def _write(self, where, field, value):
        """画面定義に書く。別の項目を選び直すときは、その行を返す"""
        document = self.document
        if field.kind == "variable" and value == fields.NEW_VARIABLE:
            document.add_variable(field.values[0], (where, field.name))
            self._fill_variables()
        elif field.kind == "sequence":
            return f"bindings.{document.add_binding(where, value)}.handler"
        elif field.kind == "handler" and field.section != "options":
            document.set_binding(where, int(field.section.split(".")[1]), value and value["handler"])
            return "bindings.add" if value is None else None
        elif field.section == "@variable":
            if field.name == "name":
                document.rename_variable(self.variable, value)
                self.variable = value
            else:
                variable = document.variables[self.variable]
                kind, initial = variable.get("type"), variable.get("value")
                if field.name == "value":
                    initial = value
                else:                           # 型を変えたら、読み替えられる初期値だけを残す
                    kind = value
                    try:
                        initial = fields.parse(fields.Field(None, "", fields.VALUE_KINDS[kind]), fields.show(initial))
                    except ValueError:
                        initial = None
                document.set_variable(self.variable, kind, initial)
            self._fill_variables()
            self.variables.selection_set(self.variable)
        else:
            document.set(where, field.section, field.name, value)
            if field.name == "id":
                self.tree.item(self._item(where), text=self._label(document.node(where)))
        return None

    # ---- コード生成 ------------------------------------------------------

    def generate(self, quiet=False):
        """保存してから、画面の属するプロジェクトのコードを生成する。できたらプロジェクトのパスを返す。
        quietなら、うまくいったときに知らせない"""
        if not self.document or not self.save():
            return None
        try:
            generate.command()
            project = generate.find_project(self.document.path)
            if project is None:
                languages = self.ask_languages()
                if not languages:
                    return None
                project = generate.create_project(self.document, languages)
            code, output = generate.run(project, self.document.path)
            if code == 2:
                if not messagebox.askyesno("コードを生成", output + "\n\n手で変えた部分を上書きしますか?", icon="warning",
                                           default="no", parent=self):
                    return None
                code, output = generate.run(project, self.document.path, force=True)
        except TkuiError as e:
            messagebox.showerror("コードを生成", str(e), parent=self)
            return None
        if code or not quiet:
            (messagebox.showerror if code else messagebox.showinfo)("コードを生成", output or f"終了コード {code}", parent=self)
        return None if code else project

    def go_to_handler(self):
        """選んでいるイベントの処理を、生成したコードの中で探す。名前が無ければ付ける。
        Vimから開いたときは、場所を書いて終わる。そうでなければ場所を知らせる"""
        title = "処理のコードへ移動"
        field = self.editing and self.editing[-1]
        if not self.document or not field or field.kind != "handler":
            self.message("右の「イベント」で、処理の行を選んでください")
            return
        if not self.value.get().strip():
            self.value.set(self.document.handler_name(self.where))
        if not self.commit():
            return
        name = self._shown(field)
        project = self.generate(quiet=True)
        if not project:
            return
        try:
            places = generate.targets(project, self.document.path)
        except TkuiError as e:
            messagebox.showerror(title, str(e), parent=self)
            return
        if self.language:
            places = [p for p in places if p[0] == self.language]
        if len(places) > 1:
            language = self.ask_language([p[0] for p in places])
            places = [p for p in places if p[0] == language]
        if not places:
            if self.language:
                messagebox.showerror(title, f"プロジェクトでは、{self.language}のコードを生成していません", parent=self)
            return
        language, path, owner = places[0]
        try:
            with open(path, encoding="utf-8-sig") as f:
                line = generate.find_handler(f.read(), language, name, owner)
        except OSError as e:
            messagebox.showerror(title, str(e), parent=self)
            return
        if line is None:
            messagebox.showerror(title, f"{path}\n{name}の定義が見つかりません", parent=self)
        elif self.jump:
            try:
                with open(self.jump, "w", encoding="utf-8") as f:
                    json.dump({"file": path, "line": line}, f, ensure_ascii=False)
            except OSError as e:
                messagebox.showerror(title, str(e), parent=self)
                return
            self.destroy()
        else:
            messagebox.showinfo(title, f"{path}\n{line}行目", parent=self)

    def ask_language(self, languages):
        """処理を探す言語を尋ねる。やめたらNone"""
        labels = dict(generate.LANGUAGES)
        window = tk.Toplevel(self)
        window.title("処理のコードへ移動")
        window.transient(self)
        window.resizable(False, False)
        ttk.Label(window, text="どの言語のコードを開きますか?").pack(padx=8, pady=8)
        result = []

        def done(language):
            result.append(language)
            window.destroy()
        for i, language in enumerate(languages):
            button = ttk.Button(window, text=labels[language], command=lambda language=language: done(language))
            button.pack(fill="x", padx=16, pady=2)
            if i == 0:
                first = button
        ttk.Button(window, text="やめる", command=window.destroy).pack(pady=8)
        window.bind("<Escape>", lambda e: window.destroy())
        window.bind("<Return>", lambda e: e.widget.invoke() if isinstance(e.widget, ttk.Button) else None)
        window.update_idletasks()
        window.grab_set()
        first.focus_set()
        self.wait_window(window)
        return result[0] if result else None

    def ask_languages(self):
        """プロジェクトが無いときに、作る言語を尋ねる。やめたら空を返す"""
        window = tk.Toplevel(self)
        window.title("プロジェクトを作る")
        window.transient(self)
        window.resizable(False, False)
        ttk.Label(window, text="この画面のプロジェクトがありません。同じフォルダに作ります。\n生成する言語を選んでください。").pack(padx=8, pady=8)
        chosen = {}
        for key, label in generate.LANGUAGES:
            chosen[key] = tk.BooleanVar(window, key == "python")
            ttk.Checkbutton(window, text=label, variable=chosen[key]).pack(anchor="w", padx=16)
        result = []

        def done():
            result.extend(key for key, _ in generate.LANGUAGES if chosen[key].get())
            window.destroy()
        buttons = ttk.Frame(window)
        buttons.pack(pady=8)
        ok = ttk.Button(buttons, text="作る", command=done)
        ok.pack(side="left", padx=8)
        ttk.Button(buttons, text="やめる", command=window.destroy).pack(side="left", padx=8)
        window.bind("<Return>", lambda e: done())
        window.bind("<Escape>", lambda e: window.destroy())
        window.update_idletasks()
        window.grab_set()
        ok.focus_set()
        self.wait_window(window)
        return result
