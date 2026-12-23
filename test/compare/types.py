"""tkinterの戻り値の値と型を書き出す。本物のTkとtuitkinterで同じになることを確かめる(types.sh参照)。"""
import tkinter as tk
import tkinter.font
from tkinter import ttk

root = tk.Tk()
root.geometry("+900+0")


def show(label, f):
    try:
        r = f()
    except Exception as e:
        r = "%s: %s" % (type(e).__name__, e)
    print(label, "->", repr(norm(r)))


def norm(r):
    """値そのものではなく、種類を比べるための整形。"""
    if isinstance(r, (tuple, list)):
        return type(r)(norm(x) for x in r)
    if isinstance(r, dict):
        return {k: norm(v) for k, v in r.items()}
    if type(r).__name__ == "Tcl_Obj":
        return "<%s %s>" % (r.typename, r)
    return r


def call(w, *names):
    for n in names:
        name, args = (n, ()) if isinstance(n, str) else (n[0], n[1:])
        show("%s.%s%r" % (w.winfo_class(), name, args), lambda: getattr(w, name)(*args))


def options(w, *names):
    for n in names:
        show("%s[%s]" % (w.winfo_class(), n), lambda: w[n])


root.title("題名")
call(root, "title", "winfo_class", "winfo_exists", "winfo_ismapped", "winfo_name", "winfo_manager", "winfo_children", "resizable",
     "overrideredirect", "state", "bindtags", "winfo_toplevel", "focus_get", "grab_current", "grab_status", "transient",
     "grid_size", "pack_slaves", "grid_slaves", ("winfo_rgb", "red"), ("winfo_pixels", 3), ("winfo_fpixels", 3))
root.resizable(0, 1)
call(root, "resizable")
root.resizable(1, 1)

v, i, d, b = tk.StringVar(value="a b"), tk.IntVar(value=3), tk.DoubleVar(value=1.5), tk.BooleanVar(value=True)
for x in (v, i, d, b):
    show(type(x).__name__, x.get)

f = tk.Frame(root)
f.pack(fill="both", expand=1, padx=(1, 2), side="left")
for k in ("side", "expand", "fill", "padx", "pady", "ipadx", "anchor", "in"):
    show("pack_info " + k, lambda: f.pack_info()[k])

e = tk.Entry(f, textvariable=v, width=12)
e.grid(row=1, column=2, columnspan=2, sticky="ew", padx=3)
for k in ("row", "column", "columnspan", "rowspan", "sticky", "padx", "pady", "ipadx", "in"):
    show("grid_info " + k, lambda: e.grid_info()[k])
f.columnconfigure(2, weight=2, minsize=4)
show("columnconfigure", lambda: f.columnconfigure(2))
show("columnconfigure weight", lambda: f.columnconfigure(2, "weight"))
call(f, "grid_size", "grid_propagate", ("rowconfigure", 1))
root.update()
call(e, "get", ("index", "end"), ("index", "insert"), "selection_present", ("select_range", 1, 2), "selection_present",
     ("index", "sel.first"), ("delete", 0, 1), "get", ("insert", "end", "z"), ("validate",))
options(e, "width", "state", "textvariable", "show", "justify", "exportselection", "takefocus", "validate", "insertwidth")

btn = tk.Button(f, text="x", command=lambda: "結果")
btn.grid()
call(btn, "invoke", "flash")
options(btn, "text", "state", "width", "height", "default", "underline", "wraplength", "anchor", "justify", "compound", "image")
cb = tk.Checkbutton(f, variable=i, onvalue=5, offvalue=0)
call(cb, "invoke", "invoke")
show("IntVar", i.get)
options(cb, "onvalue", "offvalue", "variable", "indicatoron")
rb = tk.Radiobutton(f, variable=i, value=9)
call(rb, "invoke", "select", "deselect")
options(rb, "value")

lb = tk.Listbox(f, height=4, selectmode="extended")
lb.grid()
call(lb, ("insert", "end", "a", 1, 2.5, "b c", "é"), "size", ("get", 0), ("get", 1), ("get", 0, "end"), "curselection", ("selection_set", 1, 2),
     "curselection", ("selection_includes", 1), ("index", "end"), ("index", "active"), ("nearest", 0), ("itemcget", 0, "background"),
     ("see", 2), ("get", 99), ("selection_anchor", 1), ("index", "anchor"))
options(lb, "height", "selectmode", "width", "activestyle", "listvariable", "state")

t = tk.Text(f, width=10, height=3, wrap="none")
t.grid()
call(t, ("insert", "1.0", "one two\nthree\n"), ("index", "end"), ("get", "1.0", "1.3"), ("get", "1.0", "end"), ("mark_names",), ("tag_add", "x", "1.0", "1.3"),
     ("tag_names",), ("tag_names", "1.1"), ("tag_ranges", "x"), ("tag_nextrange", "x", "1.0"), ("tag_nextrange", "x", "2.0"), ("compare", "1.0", "<", "end"), ("count", "1.0", "end", "lines"),
     ("count", "1.0", "end"), ("search", "t", "1.0"), ("search", "zz", "1.0"), ("edit_modified",), ("edit_modified", False), "edit_modified",
     ("mark_set", "m", "1.2"), ("mark_gravity", "m"), ("mark_next", "1.0"), ("mark_previous", "1.0"), ("tag_cget", "x", "underline"), ("tag_configure", "x", "foreground"),
     ("dump", "1.0", "1.5"), ("tag_bind", "x"), ("get", "9.0"), ("window_names",), ("image_names",), "debug")
options(t, "width", "height", "wrap", "state", "undo", "maxundo", "tabs", "spacing1", "autoseparators")

sc = tk.Scale(f, from_=0, to=10, resolution=0.5, orient="horizontal")
call(sc, ("set", 2.5), "get", "identify")
options(sc, "from", "to", "resolution", "orient", "digits", "showvalue", "tickinterval", "bigincrement")
sc = tk.Scale(f, from_=0, to=10)
call(sc, ("set", 2), "get")
sp = tk.Spinbox(f, from_=1, to=5, increment=1)
call(sp, "get", ("invoke", "buttonup"), "get", ("index", "end"), ("selection", "from"))
options(sp, "from", "to", "increment", "values", "wrap", "format")
sb = tk.Scrollbar(f)
call(sb, "get", ("set", 0.25, 0.5), "get", "activate")
options(sb, "orient", "jump")
pw = tk.PanedWindow(f, orient="horizontal")
pw.add(tk.Frame(pw, width=10, height=3))
call(pw, "panes", ("paneconfigure", ".zz"))
options(pw, "orient", "sashwidth", "showhandle")

m = tk.Menu(root, tearoff=0)
m.add_command(label="A", accelerator="Ctrl+A", underline=0)
m.add_separator()
m.add_checkbutton(label="C", variable=b, onvalue=True, offvalue=False)
m.add_cascade(label="D", menu=tk.Menu(m))
call(m, ("index", "end"), ("index", "C"), ("index", "none"), ("type", 0), ("type", 1), ("entrycget", 0, "label"), ("entrycget", 0, "underline"),
     ("entrycget", 2, "onvalue"), ("entrycget", 3, "menu"), ("entrycget", 0, "state"), ("invoke", 2))
show("BooleanVar", b.get)
m.delete(0, "end")
call(m, ("index", "end"))
options(m, "tearoff", "type", "postcommand")

c = tk.Canvas(f, width=100, height=80, scrollregion=(0, 0, 200, 100), highlightthickness=0)
call(c, ("create_line", 1, 2, 3, 4.5), ("create_rectangle", 10, 10, 30, 30), ("create_text", 5, 5), ("coords", 1), ("coords", 1, 1, 1, 9, 9), ("coords", 99), ("bbox", 2),
     ("bbox", 99), ("find_all",), ("find_withtag", 1), ("find_withtag", "q"), ("gettags", 1), ("addtag_withtag", "a b", 1), ("gettags", 1), ("type", 1), ("type", 9),
     ("itemcget", 1, "width"), ("itemcget", 2, "outlineoffset"), ("itemcget", 3, "text"), ("itemcget", 3, "angle"), ("itemcget", 1, "smooth"), ("itemcget", 1, "arrow"),
     ("itemcget", 1, "dash"), ("canvasx", 3), ("canvasy", 3, 2), ("focus",), ("select_item",), ("index", 3, "end"), ("move", 1, 1, 1), ("scale", 1, 0, 0, 2, 2), ("coords", 1),
     ("tag_bind", 1), ("xview",), ("find_closest", 1, 1), ("find_overlapping", 0, 0, 50, 50), ("itemconfigure", 1, "width"))
options(c, "width", "height", "scrollregion", "confine", "closeenough", "xscrollincrement", "state")

tv = ttk.Treeview(f, columns=("a", "b"), show=("tree", "headings"))
p = tv.insert("", "end", iid="p", text="親", values=(1, "x y", 2.5, True), tags=("t", "u"), open=True)
tv.insert("p", 0, iid="k", text="k")
call(tv, "get_children", ("get_children", "p"), ("item", "p"), ("item", "p", "values"), ("item", "p", "open"), ("item", "p", "tags"), ("item", "p", "text"), ("item", "k"), ("parent", "k"), ("parent", "p"),
     ("index", "k"), ("next", "k"), ("exists", "k"), ("exists", "zz"), ("set", "p"), ("set", "p", "a"), ("set", "p", "a", 7), ("set", "p", "a"), "selection",
     ("selection_set", "k"), "selection", ("focus", "k"), "focus", ("heading", "a"), ("heading", "a", "text"), ("column", "a", "stretch"), ("column", "a", "anchor"), ("column", "a", "id"),
     ("tag_has", "t"), ("tag_has", "t", "p"), ("tag_configure", "t"), ("bbox", "p"), ("item", "zz"))
options(tv, "columns", "displaycolumns", "show", "selectmode", "height")

nb = ttk.Notebook(f)
for n in "xy":
    nb.add(ttk.Frame(nb, name=n), text=n)
call(nb, "tabs", "select", ("index", "end"), ("index", "current"), ("tab", 0), ("tab", 0, "text"), ("tab", 0, "state"), ("tab", 0, "underline"), ("select", 1), "select", ("index", "current"))
cx = ttk.Combobox(f, values=("a", "b c", 3), state="readonly")
call(cx, "current", ("current", 1), "current", "get", ("set", "q"), "get", "current")
options(cx, "values", "state", "height", "width", "textvariable", "exportselection")
tb = ttk.Button(f, text="t", command=lambda: 5)
call(tb, "state", ("state", ["disabled"]), "state", ("instate", ["disabled"]), ("instate", ["!disabled"]), ("state", ["!disabled"]), "invoke")
options(tb, "text", "width", "underline", "takefocus", "style", "class", "state", "default", "compound")
tc = ttk.Checkbutton(f, variable=b)
call(tc, "invoke", "state")
pb = ttk.Progressbar(f, maximum=10, value=3)
call(pb, "step", ("step", 2.5))
options(pb, "value", "maximum", "mode", "orient", "length" if 0 else "mode")
ts = ttk.Scale(f, from_=0, to=10, value=4)
call(ts, "get", ("set", 6), "get")
options(ts, "from", "to", "value", "orient", "state")
te = ttk.Entry(f)
call(te, "get", ("insert", 0, "abc"), ("index", "end"), "validate", "get")
tsp = ttk.Spinbox(f, from_=0, to=3)
call(tsp, "get", ("set", 2), "get")
options(tsp, "from", "to", "increment", "values", "wrap")

ph = tk.PhotoImage(name="ph", width=3, height=2)
ph.put("red", (0, 0))
ph.put([["red", "blue"], ["#010203", "white"]], (1, 0))
for n, a in (("width", ()), ("height", ()), ("get", (0, 0)), ("get", (1, 1)), ("transparency_get", (0, 1)), ("transparency_get", (0, 0))):
    show("photo " + n, lambda: getattr(ph, n)(*a))
show("photo data", lambda: root.tk.call("ph", "data"))
show("image_names", lambda: "ph" in root.image_names())
show("image_types", root.image_types)
show("image type", lambda: root.tk.call("image", "type", "ph"))
options_ = ("width", "height", "file", "data", "format", "gamma")
for n in options_:
    show("photo[%s]" % n, lambda: ph[n])

fo = tk.font.Font(name="fo", family="Courier", size=11, weight="bold", underline=True)
for n in ("size", "weight", "slant", "underline", "overstrike"):
    show("font " + n, lambda: fo.actual(n))
    show("font cfg " + n, lambda: fo.cget(n))
show("font metrics", lambda: sorted(fo.metrics()))
show("font fixed", lambda: type(fo.metrics("fixed")))
show("font measure", lambda: type(fo.measure("a")))

log = []
root.bind("<<V>>", lambda ev: log.append((str(ev.type), ev.x, ev.state, ev.num, ev.char, ev.keysym, ev.delta, ev.width, ev.widget)))
root.event_generate("<<V>>", x=3)
show("virtual", lambda: log)
log.clear()
for seq in ("<Key>", "<Button>", "<ButtonRelease>", "<Motion>"):
    f.bind(seq, lambda ev: log.append((str(ev.type), type(ev.x), ev.state, ev.num, ev.char, ev.keysym, ev.keysym_num, ev.delta, ev.width, ev.focus if hasattr(ev, "focus") else None)))
f.focus_force()
root.update()
for seq, kw in (("<Key-a>", {}), ("<Control-Key-Return>", {}), ("<Key-F5>", {}), ("<Button-3>", dict(x=1, y=1)), ("<Motion>", dict(x=1, y=1, state=4)), ("<Key-Left>", {}), ("<Key-space>", {})):
    log.clear()
    f.event_generate(seq, **kw)
    show("event " + seq, lambda: log)
show("bind", f.bind)
show("event_info", lambda: "<<Copy>>" in root.event_info())
root.event_add("<<W>>", "<Control-q>", "<F2>")
show("event_info W", lambda: root.event_info("<<W>>"))
show("after", lambda: type(root.after(1000, print)))
show("after_info", lambda: type(root.tk.call("after", "info")))
show("clipboard", lambda: (root.clipboard_clear(), root.clipboard_append("あb"), root.clipboard_get()))
show("option_get", lambda: root.option_get("a", "B"))
show("winfo_atom...", lambda: root.winfo_visual() if 0 else None)
show("splitlist", lambda: root.tk.splitlist(root.winfo_geometry()) != ())
for n in ("winfo_width", "winfo_height", "winfo_x", "winfo_rootx", "winfo_reqwidth", "winfo_screenwidth", "winfo_depth", "winfo_id", "winfo_pointerx", "winfo_pointerxy", "winfo_viewable", "winfo_screen",
          "winfo_server", "winfo_vrootx", "winfo_cells", "winfo_visual", "winfo_screenmmwidth", "maxsize", "minsize", "geometry", "iconname", "frame", "attributes", "protocol", "wm_client", "aspect", "positionfrom", "winfo_interps", "group", "command"):
    show("type " + n, lambda: type(getattr(root, n)()))
tp = tk.Toplevel(root)
tp.transient(root)
call(tp, "transient", "title", "winfo_toplevel", "state", "withdraw", "state", "overrideredirect")
root.destroy()
