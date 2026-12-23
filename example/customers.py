"""普通のtkinterで書いた、ピクセルで大きさを決めている見本。このファイルは端末用に何も変えていない。

    python3 example/customers.py                                  ウィンドウで表示
    python3 -m tuitkinter --pixels 8x16 example/customers.py      端末に表示
"""
import csv
import tkinter as tk
from tkinter import filedialog, messagebox, ttk


class App(tk.Tk):
    def __init__(self):
        super().__init__()
        self.title("顧客管理")
        w, h = 900, 560
        x = (self.winfo_screenwidth() - w) // 2
        y = (self.winfo_screenheight() - h) // 2
        self.geometry(f"{w}x{h}+{x}+{y}")

        side = tk.Frame(self, width=180, bg="#2c3e50")
        side.pack(side="left", fill="y")
        side.pack_propagate(False)
        for text, command in (("追加", self.add), ("削除", self.remove), ("開く", self.load),
                              ("保存", self.save), ("終了", self.destroy)):
            tk.Button(side, text=text, bg="#34495e", fg="white", command=command).pack(fill="x", padx=10, pady=5)

        main = ttk.Frame(self, padding=20)
        main.pack(side="left", fill="both", expand=True)
        main.rowconfigure(1, weight=1)
        main.columnconfigure(1, weight=1)

        self.name = tk.StringVar()
        ttk.Label(main, text="名前").grid(row=0, column=0, sticky="w")
        entry = ttk.Entry(main, textvariable=self.name, width=30)
        entry.grid(row=0, column=1, sticky="w", padx=10)
        entry.bind("<Return>", lambda event: self.add())
        entry.focus()

        self.list = ttk.Treeview(main, columns=("name", "age", "mail"), show="headings", height=6)
        for column, text, width in (("name", "名前", 120), ("age", "年齢", 60), ("mail", "メール", 220)):
            self.list.heading(column, text=text)
            self.list.column(column, width=width)
        for i in range(5):
            self.list.insert("", "end", values=(f"利用者{i}", 20 + i, f"user{i}@example.com"))
        self.list.grid(row=1, column=0, columnspan=2, sticky="nsew", pady=10)
        self.list.bind("<<TreeviewSelect>>", self.show)

        self.detail = tk.StringVar(value="一覧から選んでください")
        box = tk.LabelFrame(main, text="詳細", padx=10, pady=10)
        box.grid(row=2, column=0, columnspan=2, sticky="ew")
        tk.Label(box, textvariable=self.detail).pack(anchor="w")

    def add(self):
        name = self.name.get().strip()
        if not name:
            messagebox.showwarning("追加", "名前を入力してください")
            return
        self.list.insert("", "end", values=(name, "-", "-"))
        self.name.set("")

    def remove(self):
        chosen = self.list.selection()
        if chosen and messagebox.askyesno("削除", f"{len(chosen)}件を削除しますか"):
            self.list.delete(*chosen)

    FILES = (("CSV", "*.csv"), ("すべて", "*"))

    def load(self):
        path = filedialog.askopenfilename(filetypes=self.FILES)
        if path:
            with open(path, newline="", encoding="utf-8") as f:
                rows = [row for row in csv.reader(f) if len(row) == 3]
            self.list.delete(*self.list.get_children())
            for row in rows:
                self.list.insert("", "end", values=row)

    def save(self):
        path = filedialog.asksaveasfilename(filetypes=self.FILES, initialfile="customers.csv")
        if path:
            with open(path, "w", newline="", encoding="utf-8") as f:
                csv.writer(f).writerows(self.list.item(i, "values") for i in self.list.get_children())

    def show(self, event):
        self.detail.set(" / ".join("、".join(map(str, self.list.item(i, "values"))) for i in self.list.selection()))


App().mainloop()
