"""Pythonのtkinterを端末に表示するパッケージ(tuitkinter)のテスト。

実行: make python-test
"""
import os
import re
import subprocess
import sys
import tempfile
import textwrap
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
PACKAGE = os.environ.get("TUITKINTER_PATH", os.path.join(os.path.dirname(HERE), "build", "python"))


def run(code, *args, module=False, **env):
    """別のプロセスで実行し、(終了コード, 標準出力, 標準エラー出力)を返す。"""
    with tempfile.TemporaryDirectory() as d:
        path = os.path.join(d, "app.py")
        with open(path, "w", encoding="utf-8") as f:
            f.write(textwrap.dedent(code))
        cmd = [sys.executable] + (["-m", "tuitkinter", *(module if isinstance(module, list) else [])] if module else []) + [path, *args]
        e = dict(os.environ, PYTHONPATH=PACKAGE, TUITK_BACKEND="headless", TUITK_SIZE="80x24", TUITK_ROOT="fullscreen", TUITK_TASKBAR="off", PYTHONIOENCODING="utf-8")
        e.update(env)
        p = subprocess.run(cmd, env=e, capture_output=True, encoding="utf-8", timeout=60, stdin=subprocess.DEVNULL)
        return p.returncode, p.stdout.replace("\r\n", "\n"), p.stderr.replace("\r\n", "\n")


class Loading(unittest.TestCase):
    def test_import(self):
        rc, out, err = run("""
            import tuitkinter as tk
            from tuitkinter import ttk, messagebox, filedialog, colorchooser, dnd
            import tuitkinter.font as font
            print(tk.ttk is ttk, ttk.Button.__mro__[1].__module__, issubclass(font.Font, object))
            r = tk.Tk()
            print(r.tk.call("tk", "windowingsystem"), tk.Label().master is r)
            """)
        self.assertEqual((rc, out), (0, "True tuitkinter.ttk True\ntui True\n"), err)

    def test_tkinter_is_untouched(self):
        rc, out, err = run("""
            import tkinter, tkinter.ttk
            before = dict(vars(tkinter))
            import tuitkinter as tk
            from tuitkinter import ttk
            import tkinter.font
            print(tk.Tk is not tkinter.Tk, ttk.Button is not tkinter.ttk.Button, tk.TclError is tkinter.TclError)
            print(all(getattr(tkinter, k) is v for k, v in before.items() if k != "__builtins__"))
            tk.Tk()
            print(tkinter._default_root, tkinter.Tcl().eval("info commands winfo"))
            """)
        self.assertEqual((rc, out), (0, "True True True\nTrue\nNone \n"), err)

    def test_mainloop(self):
        rc, out, err = run("""
            import tuitkinter as tk
            r = tk.Tk()
            r.after(1, r.quit)
            r.mainloop()
            print("quit", r.winfo_exists())
            def nested():
                r.after(1, r.destroy)
                r.mainloop()
                print("inner")
            r.after(1, nested)
            tk.mainloop()
            print("outer")
            r = tk.Tk()
            r.after(1, lambda: r.tk.eval("destroy ."))
            r.mainloop()
            r = tk.Tcl()
            r.loadtk()
            r.destroy()
            print("end")
            """)
        self.assertEqual((rc, out), (0, "quit 1\ninner\nouter\nend\n"), err)

    def test_star_import(self):
        rc, out, err = run("from tuitkinter import *\nprint(Tk().winfo_class(), END)")
        self.assertEqual((rc, out), (0, "Tk end\n"), err)

    def test_run_unchanged_script(self):
        rc, out, err = run("""
            import sys, tkinter
            print(__name__, sys.argv[1:], tkinter.Tk().tk.call("tk", "windowingsystem"))
            """, "a", "b", module=True)
        self.assertEqual((rc, out), (0, "__main__ ['a', 'b'] tui\n"), err)

    def test_imagetk_is_an_error(self):
        # PillowのImageTkと同じ順で呼ぶ、代わりのPILを使う
        rc, out, err = run("""
            import os, sys, tkinter
            d = os.path.join(sys.path[0], "PIL"); os.mkdir(d)
            open(os.path.join(d, "__init__.py"), "w").close()
            with open(os.path.join(d, "ImageTk.py"), "w") as f:
                f.write("def attach(tk):\\n    from . import _imagingtk\\n    _imagingtk.tkinit(tk.interpaddr())\\n")
            from PIL import ImageTk
            r = tkinter.Tk()
            try:
                ImageTk.attach(r.tk)
            except NotImplementedError as e:
                print("PIL.ImageTk" in str(e), "PNG" in str(e))
            """, module=True)
        self.assertEqual((rc, out), (0, "True True\n"), err)

    def test_unchanged_library(self):
        rc, out, err = run("""
            import turtle, tkinter.ttk, tuitkinter
            turtle.forward(50)
            print(turtle.pos(), turtle.getcanvas().tk.call("tk", "windowingsystem"), tkinter is tuitkinter)
            """, module=True)
        self.assertEqual((rc, out), (0, "(50.00,0.00) tui True\n"), err)

    PIXELS = """
            r = tk.Tk()
            f = tk.Frame(r, width=200, height=2)
            f.pack(padx=10, anchor="w")
            r.update()
            print(f.winfo_width(), f.winfo_x(), r.winfo_screenwidth())
            """

    def test_root(self):
        """--rootで最初の窓の状態を選ぶ。指定が無ければTUITK_ROOTに従う"""
        app = """
            import tkinter as tk
            r = tk.Tk(); tk.Label(r, text="x").pack(); r.update()
            print(r.state(), r.attributes("-fullscreen"), r.winfo_width())
            """
        self.assertEqual(run(app, module=["--root", "zoomed"])[:2], (0, "zoomed 0 78\n"))
        self.assertEqual(run(app, module=["--root=normal"], TUITK_ROOT="zoomed")[:2], (0, "normal 0 1\n"))
        self.assertEqual(run(app, module=True, TUITK_ROOT="zoomed")[:2], (0, "zoomed 0 78\n"))
        self.assertEqual(run(app, module=True)[:2], (0, "normal 1 80\n"))
        self.assertEqual(run("", module=["--root", "big"])[0], 2)

    def test_pixels(self):
        out = "200 8 640\n"
        self.assertEqual(run("            import tkinter as tk" + self.PIXELS, module=["--pixels", "8x16"])[:2], (0, out))
        self.assertEqual(run("            import tkinter as tk" + self.PIXELS, module=["--pixels=8x16"])[:2], (0, out))
        self.assertEqual(run("            import tuitkinter as tk; tk.pixelcell(8, 16); tk.Tk().destroy()" + self.PIXELS)[:2],
                         (0, out))
        self.assertEqual(run("            import tkinter as tk" + self.PIXELS, module=True)[:2], (0, "60 10 80\n"))
        self.assertEqual(run("", module=["--pixels", "8"])[0], 2)
        rc, out, err = run("""
            import tuitkinter as tk
            print(tk.pixelcell())
            tk.Tk()
            tk.pixelcell(8, 16)
            """)
        self.assertEqual((rc, out), (1, "(1, 1)\n"))
        self.assertIn("RuntimeError", err)

    def test_exit_code(self):
        self.assertEqual(run("import tkinter, sys\ntkinter.Tk()\nsys.exit(3)", module=True)[0], 3)

    def test_uncaught_exception(self):
        rc, out, err = run("import tkinter\ntkinter.Tk()\nraise RuntimeError('x')", module=True)
        self.assertEqual(rc, 1)
        self.assertIn("RuntimeError: x", err)


def gui(body):
    """rootを用意した中でbodyを実行し、標準出力を返す。"""
    code = ("import tkinter as tk\nfrom tkinter import ttk, messagebox, simpledialog, scrolledtext, font\n"
            "root = tk.Tk()\nscreen = lambda: [s.rstrip() for s in root.tk.splitlist(root.tk.call('tuitk::screen'))]\n"
            "inject = lambda *a: (root.tk.call('tuitk::inject', *a), root.update())\n") + textwrap.dedent(body)
    rc, out, err = run(code, module=True)
    if rc or err:
        raise AssertionError("exit %d\n%s%s" % (rc, out, err))
    return out


class Testing(unittest.TestCase):
    """tuitkinter.testing。環境変数を空にして、Screenが自分でheadlessに切り替えることも確かめる"""

    NOENV = dict(TUITK_BACKEND="", TUITK_SIZE="", TUITK_ROOT="", TUITK_TASKBAR="")

    def check(self, code, expected, module=False):
        rc, out, err = run(code, module=module, **self.NOENV)
        self.assertEqual((rc, out), (0, expected), err)

    def test_flow(self):
        self.check("""
            import tkinter as real
            from tuitkinter import testing
            def app():
                import tkinter as tk
                r = tk.Tk(); e = tk.Entry(r); e.pack(); e.focus_set()
                status = tk.Label(r, text="ready"); status.pack()
                def save():
                    status.configure(text="saved " + e.get())
                    r.after(50, lambda: status.configure(text="done \u6771\u4eac"))
                tk.Button(r, text="Save", command=save).pack()
                r.bind("<Control-s>", lambda ev: status.configure(text="key"))
                r.bind("<KeyRelease-x>", lambda ev: status.configure(text="up"))
                return tk
            for i in range(2):
                with testing.Screen(40, 10) as s:
                    tk = app()
                    print(tk is not real, tk.__name__, len(s.lines()), max(map(len, s.lines())) <= 40)
                    s.type("ab\u6771c")
                    s.click("Save")
                    print(repr(s.lines()[1].strip()), s.find("Save"))
                    x, y = s.wait_for("done")
                    print(s.find("\u4eac") == (x + 7, y), s.cell(x + 5, y), s.cell(x + 6, y).width)
                    s.press("Control-s"); print("key" in s.text())
                    s.release("x"); print("up" in s.text())
                    s.resize(30, 6); print(len(s.lines()), s.size)
                    s.root.after(10000, print, "never")
                import tkinter
                print(tkinter is real)
            """, ("True tuitkinter 10 True\n'saved ab\u6771c' (18, 2)\n"
                  "True Cell(char='\u6771', width=2, fg='default', bg='default', attrs=()) 0\n"
                  "True\nTrue\n6 (30, 6)\nTrue\n") * 2)

    def test_errors(self):
        self.check("""
            from tuitkinter import testing
            with testing.Screen() as s:
                import tkinter as tk
                r = tk.Tk(); tk.Button(r, text="Boom", command=lambda: 1 / 0).pack()
                try:
                    s.click("Boom")
                except ZeroDivisionError as e:
                    print("raised", e.__traceback__ is not None)
                for f in (lambda: s.click("nothing"), lambda: s.wait_for("nothing", 0.05)):
                    try:
                        f()
                    except AssertionError as e:
                        print(str(e).splitlines()[0])
                for key in ("Hyper-a", "Control-"):
                    try:
                        s.press(key)
                    except ValueError as e:
                        print("ValueError")
                print(testing.Screen._parse_key("Control--"), testing.Screen._parse_key("-"))
                try:
                    testing.Screen().start()
                except RuntimeError as e:
                    print(e)
            with testing.Screen(raise_errors=False) as s:
                import tkinter as tk
                r = tk.Tk(); tk.Button(r, text="Boom", command=lambda: 1 / 0).pack()
                s.click("Boom"); print("not raised")
            """, "raised True\n'nothing' is not on the screen:\n'nothing' did not appear within 0.05s:\n"
                 "ValueError\nValueError\n('-', 'Control') ('-', '')\n"
                 "tuitk is already showing a screen: destroy the other Tk windows first\nnot raised\n")

    def test_under_module_runner(self):
        """python -m tuitkinter で動かしているときは、差し替えたままにする"""
        self.check("""
            import tkinter
            from tuitkinter import testing
            with testing.Screen(20, 4) as s:
                r = tkinter.Tk(); tkinter.Label(r, text="hi").pack()
                print(s.text().strip())
            import tkinter as again
            print(again.__name__, again is tkinter)
            """, "hi\ntuitkinter True\n", module=True)


class Console(unittest.TestCase):
    maxDiff = None
    """画面の中のコンソールで、Pythonを評価する(python -m tuitkinter --console)"""

    def test_console(self):
        rc, out, err = run("""
            import tkinter as tk
            r = tk.Tk()
            value = 20
            def inject(*keys):
                for k in keys:
                    r.tk.call("tuitk::inject", "key", *k.split())
                r.update()
            def type_line(s):
                for ch in s:
                    r.tk.call("tuitk::inject", "key", ch)
                inject("Return")
            inject("F12")
            for line in ("value + 1", "value = 2; print('printed')", "def f(x):", "    return x * value", "", "f(5)",
                         "1/0", "import tkinter; tkinter is tk", "input()", "if True"):
                type_line(line)
            text = r.tk.call(".tuitk_console.t", "get", "1.0", "end")
            print(text.rstrip())
            print("errors", r.tk.call(".tuitk_console.t", "tag", "ranges", "error") != (), "value", value)
            """, module=["--console"])
        self.assertEqual(rc, 0, err)
        # 構文エラーの表示はPythonの版で違うので、そこは種類だけを確かめる
        out, _, syntax = out.partition(">>> if True\n")
        self.assertIn("SyntaxError", syntax)
        self.assertTrue(syntax.endswith(">>>\nerrors True value 2\n"), syntax)
        self.assertEqual(out, textwrap.dedent("""\
            >>> value + 1
            21
            >>> value = 2; print('printed')
            printed
            >>> def f(x):
            ...     return x * value
            ... 
            >>> f(5)
            10
            >>> 1/0
            Traceback (most recent call last):
              File "<console>", line 1, in <module>
            ZeroDivisionError: division by zero
            >>> import tkinter; tkinter is tk
            True
            >>> input()
            Traceback (most recent call last):
              File "<console>", line 1, in <module>
            RuntimeError: standard input is not available in the console (the terminal is used by the screen)
            """))

    def test_attach(self):
        # 待ち受けるプログラムが、別のスレッドからつなぐ側(python -m tuitkinter --attach)を動かす
        name = "pyattach-%d" % os.getpid()
        rc, out, err = run("""
            import os, subprocess, sys, threading, tkinter as tk
            r = tk.Tk()
            value = 20
            done = []
            def client():
                env = dict(os.environ, TUITK_ATTACH_PASSWORD="secret")
                env.pop("TUITK_ATTACH", None)
                p = subprocess.run([sys.executable, "-m", "tuitkinter", "--attach", sys.argv[1]],
                                   input="value + 1\\nvalue = 2; print('printed')\\ndef f(x):\\n    return x * value\\n\\nf(5)\\n",
                                   capture_output=True, encoding="utf-8", env=env, timeout=30)
                done.append(p)
            threading.Thread(target=client).start()
            def check():
                if not done:
                    r.after(50, check)
                    return
                p = done[0]
                print(p.returncode, repr(p.stdout.replace("\\r\\n", "\\n")), repr(p.stderr), value)
                r.destroy()
            check()
            r.mainloop()
            """, name, module=["--allow-attach=" + name], TUITK_ATTACH_PASSWORD="secret")
        self.assertEqual((rc, out), (0, "0 '21\\nprinted\\n10\\n' '' 2\n"), err)

    def test_detach(self):
        # つないだ側のexit()、quit()、sys.exit()は切るだけで、つないだ先は動き続ける。数は終了コードになる
        name = "pydetach-%d" % os.getpid()
        rc, out, err = run("""
            import builtins, os, subprocess, sys, threading, tkinter as tk
            r = tk.Tk()
            done = []
            def client():
                env = dict(os.environ, TUITK_ATTACH_PASSWORD="secret")
                env.pop("TUITK_ATTACH", None)
                for source in ("print('bye'); exit(3)\\n1\\n", "quit\\n", "import sys\\nsys.exit(4)\\n",
                               "try:\\n    detach()\\nexcept SystemExit:\\n    pass\\n\\n"):
                    p = subprocess.run([sys.executable, "-m", "tuitkinter", "--attach", sys.argv[1]], input=source,
                                       capture_output=True, encoding="utf-8", env=env, timeout=30)
                    done.append((p.returncode, p.stdout.replace("\\r\\n", "\\n")))
                done.append(None)
            threading.Thread(target=client).start()
            def check():
                if None not in done:
                    r.after(50, check)
                    return
                print(done[:-1], type(builtins.exit).__name__, hasattr(builtins, "detach"))
                r.destroy()
            check()
            r.mainloop()
            """, name, module=["--allow-attach=" + name], TUITK_ATTACH_PASSWORD="secret")
        self.assertEqual((rc, out), (0, "[(3, 'bye\\n'), (0, ''), (4, ''), (0, '')] Quitter False\n"), err)

    def test_help(self):
        rc, out, err = run("", module=["--help"])
        self.assertEqual((rc, out.splitlines()[0][:26]), (0, "usage: python -m tuitkinte"), err)


@unittest.skipIf(os.name == "nt", "端末(pty)はPOSIXだけ")
class TerminalOutput(unittest.TestCase):
    """本物の端末(pty)で、画面を使っている間の出力をためておくこと"""

    APP = """
        import os, subprocess, sys, tkinter as tk
        r = tk.Tk()
        def work():
            print("py-print"); os.write(1, b"os-write\\n"); subprocess.run(["echo", "child"]); r.tk.call("puts", "tcl")
            os.write(2, b"os-error\\n")
            if sys.argv[1:] == ["crash"]: os.kill(os.getpid(), 11)
            r.after(50, r.destroy)
        r.update(); r.after(50, work); r.mainloop()      # 画面が開いてから(遅い機械やqemuでは、開くまでに50msより長くかかる)
        """

    def run_in_pty(self, *args, **env):
        code, text = self.pty(self.APP, args, env)
        before, _, rest = text.partition("\033[?1049h")
        screen, _, after = rest.rpartition("\033[?1049l")
        words = ("os-write", "child", "tcl", "os-error", "py-print")
        return code, [w for w in words if w in before + screen], [w for w in sorted(words, key=lambda w: after.find(w)) if w in after]

    def pty(self, app, args=(), env={}, send=b""):
        """端末(pty)の中でappを動かし、(終了コード, 端末に届いた文字列)を返す。sendは、画面が開いたら端末から送る"""
        import fcntl, pty, select, struct, termios
        master, slave = pty.openpty()
        fcntl.ioctl(slave, termios.TIOCSWINSZ, struct.pack("HHHH", 24, 80, 0, 0))
        with tempfile.TemporaryDirectory() as d:
            path = os.path.join(d, "app.py")
            with open(path, "w", encoding="utf-8") as f:
                f.write(textwrap.dedent(app))
            e = dict(os.environ, PYTHONPATH=PACKAGE, TERM="xterm", PYTHONIOENCODING="utf-8", **env)
            e.pop("TUITK_BACKEND", None)
            p = subprocess.Popen([sys.executable, "-m", "tuitkinter", path, *args], env=e, stdin=slave, stdout=slave,
                                 stderr=slave, close_fds=True)
            os.close(slave)
            data = b""
            while send and b"\033[?2004h" not in data and select.select([master], [], [], 20)[0]:
                data += os.read(master, 65536)
            if send:
                os.write(master, send)
            while select.select([master], [], [], 20)[0]:
                try:
                    chunk = os.read(master, 65536)
                except OSError:
                    break
                if not chunk:
                    break
                data += chunk
            os.close(master)
            code = p.wait(10)
        return code, data.decode("utf-8", "replace").replace("\r\n", "\n")

    def test_held_until_the_screen_closes(self):
        self.assertEqual(self.run_in_pty(), (0, [], ["os-write", "child", "tcl", "os-error", "py-print"]))

    def test_held_output_is_shown_after_a_crash(self):
        code, during, after = self.run_in_pty("crash")
        self.assertEqual((code, during, after), (-11, [], ["os-write", "child", "tcl", "os-error"]))

    def test_clipboard_and_paste(self):
        import base64
        code, text = self.pty("""
            import tkinter as tk
            r = tk.Tk(); e = tk.Entry(r); e.pack(); e.focus_set()
            r.clipboard_clear(); r.clipboard_append("日本\\n")
            r.bind("<Key-x>", lambda ev: (print(repr(e.get()), repr(r.clipboard_get())), r.destroy()))
            r.mainloop()
            """, send="\033[200~ab\r貼り\033[201~x".encode())
        self.assertEqual(code, 0)
        self.assertIn("\033]52;c;" + base64.b64encode("日本\n".encode()).decode() + "\a", text)
        self.assertIn("'ab\\n貼りx' 'ab\\n貼り'", text)
        self.assertIn("\033[?2004l", text)
        frame = text[text.index("\033[?2026h"):]          # 描画は同期出力で囲む
        self.assertLess(frame.index("\033[1;1H"), frame.index("\033[?2026l"))

    def test_ambiguous_width(self):
        """曖昧な幅の文字を書いてカーソルの位置を問い合わせ、端末の返事で幅を決める。先に届いた入力は失わない"""
        app = """
            import tkinter as tk
            r = tk.Tk(); e = tk.Entry(r); e.pack(); e.focus_set()
            r.update(); r.after(500, lambda: (print("width", r.tk.call("tuitk::ambiguous"), repr(e.get())), r.destroy()))
            r.mainloop()
            """
        for reply, width in ((b"\033[1;3R", 2), (b"\033[1;2R", 1), (b"", 1)):
            code, text = self.pty(app, send=b"ab" + reply + b"c")
            self.assertEqual(code, 0)
            self.assertIn("\033[H\u2500\033[6n", text)
            self.assertIn(f"width {width} 'abc'", text)
        code, text = self.pty(app, env={"TUITK_AMBIGUOUS": "2"})          # 指定があれば問い合わせない
        self.assertNotIn("\033[6n", text)
        self.assertIn("width 2 ''", text)

    def test_title(self):
        """手前の窓の題名を端末の題名にし、終わるときに元の題名を戻すよう頼む"""
        app = """
            import tkinter as tk
            r = tk.Tk(); r.title("Main\tWindow")
            def dialog():
                t = tk.Toplevel(r); t.title("Dialog \u6771\u4eac"); r.update()
                r.after(100, lambda: (t.destroy(), r.update(), r.after(100, lambda: (r.title("\u6771" * 100 + "x"), r.update(), r.after(100, r.destroy)))))
            # 題名を変えるたびに描く(遅い機械やqemuでも、途中の題名を飛ばさない)
            r.update(); r.after(100, dialog); r.mainloop()
            """
        code, text = self.pty(app)
        self.assertEqual(code, 0)
        titles = re.findall("\033\\]2;([^\007]*)\007", text)
        # 長い題名は、文字の途中で切らない(バイト数で252まで)
        self.assertEqual(titles, ["MainWindow", "Dialog \u6771\u4eac", "MainWindow", "\u6771" * 84])
        self.assertLess(text.index("\033[22;0t"), text.index("\033]2;"))
        self.assertGreater(text.rindex("\033[23;0t"), text.rindex("\033]2;"))
        code, text = self.pty(app, env={"TUITK_TITLE": "off"})
        self.assertEqual(code, 0)
        self.assertNotIn("\033]2;", text)

    def test_focus(self):
        """端末にフォーカスの知らせを頼み、届いた知らせを<FocusOut>と<FocusIn>にする"""
        app = """
            import tkinter as tk
            r = tk.Tk(); e = tk.Entry(r); e.pack(); e.focus_set()
            e.bind("<FocusOut>", lambda ev: print("out", repr(r.focus_get())))
            e.bind("<FocusIn>", lambda ev: print("in", r.focus_get()))
            r.update(); r.after(500, r.destroy); r.mainloop()
            """
        code, text = self.pty(app, send=b"\033[O\033[I")
        self.assertEqual(code, 0)
        self.assertIn("\033[?1004h", text)
        self.assertIn("out None\nin .!entry", text.replace("\r\n", "\n"))   # 画面を閉じた後に、ためた出力が出る

    def test_frame_rate(self):
        app = """
            import time, tkinter as tk
            r = tk.Tk(); l = tk.Label(r, text="start"); l.pack()
            def step(i):
                if i == 0: r.t0 = time.monotonic()
                l.configure(text=f"n{i:03d}")
                if i < 150: r.after(1, step, i + 1)
                else:
                    l.configure(text="ZZZZZZ")
                    r.after(200, lambda: (print("elapsed %.3f" % (time.monotonic() - r.t0)), r.destroy()))
            r.after(50, step, 0); r.mainloop()
            """
        frames = {}
        for fps in ("", "20", "0"):
            code, text = self.pty(app, env={"TUITK_MAX_FPS": fps} if fps else {})
            self.assertEqual(code, 0)
            self.assertIn("ZZZZZZ", text)                        # 最後の内容は必ず送る
            frames[fps] = text.count("\033[?2026h")
            if fps == "20":
                # 書き換えにかかった時間はマシンの速さで変わるので、測った時間から上限を決める
                elapsed = float(re.search(r"elapsed ([0-9.]+)", text).group(1))
        self.assertLess(frames["20"], frames[""])
        self.assertLess(frames[""], frames["0"])
        self.assertLessEqual(frames["20"], 2 + 20 * elapsed)
        self.assertGreater(frames["0"], 100)

    def test_pass(self):
        code, during, after = self.run_in_pty(TUITK_OUTPUT="pass")
        self.assertEqual((code, during), (0, ["os-write", "child", "tcl", "os-error"]))


class Widgets(unittest.TestCase):
    def test_tk_widgets(self):
        names = ("Frame LabelFrame Label Button Checkbutton Radiobutton Entry Spinbox Listbox Scrollbar Scale "
                 "PanedWindow Text Canvas Menu Menubutton Toplevel")
        out = gui("""
            for n in %r.split():
                w = getattr(tk, n)(root)
                assert w.winfo_class(), n
                options = w.configure()
                for k, v in options.items():
                    if len(v) == 5:
                        assert w.cget(k) is not None
                w.configure({k: w.cget(k) for k, v in options.items() if len(v) == 5 and k not in ("class", "container", "visual", "colormap", "screen", "use")})
                w.destroy()
            print("ok")
            """ % names)
        self.assertEqual(out, "ok\n")

    def test_ttk_widgets(self):
        names = ("Frame LabelFrame Label Button Checkbutton Radiobutton Entry Combobox Spinbox Menubutton Notebook "
                 "Panedwindow Progressbar Scale LabeledScale Scrollbar Separator Treeview OptionMenu")
        out = gui("""
            v = tk.StringVar()
            for n in %r.split():
                c = getattr(ttk, n)
                w = c(root, v, "a", "a", "b") if n == "OptionMenu" else c(root)
                w.configure()
                w.state()
                w.destroy()
            print("ok")
            """ % names)
        self.assertEqual(out, "ok\n")

    def test_layout_and_variable(self):
        out = gui("""
            v = tk.StringVar(value="太郎")
            tk.Label(root, text="名前").grid(row=0, column=0)
            e = tk.Entry(root, textvariable=v, width=8)
            e.grid(row=0, column=1)
            e.focus_set()
            e.icursor("end")
            root.update()
            inject("key", "x")
            print(v.get(), screen()[0].strip())
            """)
        self.assertEqual(out, "太郎x 名前太郎x\n")

    def test_button_and_events(self):
        out = gui("""
            log = []
            b = tk.Button(root, text="押す", command=lambda: log.append("cmd"))
            b.place(x=0, y=0)
            b.bind("<Button-1>", lambda e: log.append((e.x, e.y, e.num, e.widget is b, e.type == tk.EventType.ButtonPress)))
            root.bind("<Control-s>", lambda e: log.append((e.keysym, e.state & 4)))
            root.update()
            inject("press", 1, 2, 0)
            inject("release", 1, 2, 0)
            inject("key", "s", "Control")
            print(log)
            """)
        self.assertEqual(out, "[(2, 0, 1, True, True), 'cmd', ('s', 4)]\n")

    def test_messagebox_and_simpledialog(self):
        out = gui("""
            root.after(50, lambda: inject("key", "Return"))
            print(messagebox.askyesno("t", "よいですか"))
            def answer():
                for k in "42":
                    inject("key", k)
                inject("key", "Return")
            root.after(50, answer)
            print(simpledialog.askinteger("t", "数", parent=root))
            """)
        self.assertEqual(out, "True\n42\n")

    def test_filedialog(self):
        out = gui("""
            import os, tempfile
            from tkinter import filedialog
            d = os.path.realpath(tempfile.mkdtemp())
            for f in ("a.txt", "日本.txt", "c.py"):
                open(os.path.join(d, f), "w").close()
            name = lambda p: (type(p).__name__, os.path.basename(p), os.path.samefile(os.path.dirname(p), d))
            def keys(*names):
                root.after(50, lambda: [inject("key", k) for k in names])
            types = (("Text", "*.txt"), ("Python", (".py", ".pyw")))
            var = tk.StringVar()
            keys("a", "Return")
            print(name(filedialog.askopenfilename(initialdir=d, filetypes=types, typevariable=var)), var.get())
            keys("Escape")
            print(repr(filedialog.askopenfilename(initialdir=d)))
            keys("Down", "Down", "Return")
            print([os.path.basename(p) for p in filedialog.askopenfilenames(initialdir=d)])
            keys("n", "Return")
            print(name(filedialog.asksaveasfilename(initialdir=d, defaultextension=".txt", parent=root)))
            keys("Return")
            print(os.path.samefile(filedialog.askdirectory(initialdir=d, mustexist=True), d))
            for f in os.listdir(d):
                os.remove(os.path.join(d, f))
            os.rmdir(d)
            """)
        self.assertEqual(out, "('str', 'a.txt', True) Text\n''\n['a.txt']\n('str', 'n.txt', True)\nTrue\n")

    def test_style(self):
        out = gui("""
            s = ttk.Style()
            print(sorted(s.theme_names()), s.theme_use())
            s.theme_use("clam")
            print(s.theme_use())
            s.configure("My.TButton", background="#102030", padding=(1, 0), font=("Arial", 9, "bold"))
            s.map("My.TButton", background=[("disabled", "red"), ("!disabled", "active", "#405060")])
            print(s.lookup("My.TButton", "background"), s.lookup("My.TButton", "background", ["active"]))
            print(s.map("My.TButton", "background"), s.configure("My.TButton", "padding"))
            print(s.configure("My.TButton")["background"], repr(s.lookup("TFrame", "nosuch")))
            print(s.layout("TButton")[0][0], "border" in s.element_names(), s.element_options("Button.border"))
            s.layout("Plain.TNotebook.Tab", [])
            s.layout("Treeview", [("Treeview.treearea", {"sticky": "nswe"})])
            print(s.layout("Plain.TNotebook.Tab"), s.layout("Treeview"))
            s.theme_create("mine", parent="clam", settings={"TLabel": {"configure": {"foreground": "blue"}}})
            s.theme_use("mine")
            print(s.lookup("TLabel", "foreground"))
            b = ttk.Button(root, text="x")
            try:
                b.configure(style="No.Such")
            except tk.TclError as e:
                print(e)
            print(repr(str(b.cget("style"))))
            """)
        self.assertEqual(out.splitlines(), [
            "['alt', 'clam', 'classic', 'default'] default", "clam", "#102030 #405060",
            "[('disabled', 'red'), ('!disabled', 'active', '#405060')] 1 0", "#102030 ''",
            "Button.border True ('background', 'borderwidth', 'relief')",
            "[('null', {'sticky': 'nswe'})] [('Treeview.treearea', {'sticky': 'nswe'})]",
            "blue", "Layout No.Such not found", "''"])

    def test_canvas_and_treeview(self):
        out = gui("""
            c = tk.Canvas(root, width=160, height=64)
            i = c.create_rectangle(10, 10, 50, 50, fill="red", tags=("a", "b"))
            c.move("a", 5, 5)
            print(c.coords(i), c.bbox("all"), c.find_overlapping(0, 0, 20, 20), c.itemcget(i, "fill"), c.gettags(i))
            t = ttk.Treeview(root, columns=("x",))
            p = t.insert("", "end", text="親", values=("1",))
            k = t.insert(p, "end", text="子")
            print(t.get_children(), t.get_children(p) == (k,), t.item(p, "values"), t.item(p)["text"])
            """)
        self.assertEqual(out, "[15.0, 15.0, 55.0, 55.0] (14, 14, 56, 56) (1,) red ('a', 'b')\n('I001',) True ('1',) 親\n")

    def test_value_types(self):
        out = gui("""
            t = ttk.Treeview(root, columns=("a", "b c"))
            c = ttk.Combobox(root, values=("x", "y z"))
            s = ttk.Scale(root, from_=0, to=10, value=4)
            b = ttk.Button(root, text="b")
            b.state(["disabled"])
            print(t["columns"], c["values"], s.get() + 1, b.state(), root.resizable(), root.winfo_rgb("red"))
            print(tk.Entry(root)["justify"] == "left", root.nametowidget(root.winfo_pathname(b.winfo_id())) is b)
            """)
        self.assertEqual(out, "('a', 'b c') ('x', 'y z') 5 ('disabled',) (1, 1) (65535, 0, 0)\nTrue True\n")

    def test_virtual_events(self):
        rc, out, err = run("""
            import tuitkinter as tk
            r = tk.Tk(); e = tk.Entry(r); e.pack(); t = tk.Text(r, undo=True); t.pack(); r.update()
            e.insert(0, "abc"); e.focus_force()
            e.event_generate("<<SelectAll>>"); e.event_generate("<<Cut>>")
            t.event_generate("<<Paste>>"); t.event_generate("<<Paste>>"); t.event_generate("<<Undo>>")
            print(repr(e.get()), r.clipboard_get(), t.get("1.0", "end-1c"))
            closed = []; r.protocol("WM_DELETE_WINDOW", lambda: closed.append(1))
            r.bind("<Control-c>", lambda ev: print("app")); e.event_generate("<Control-c>"); print(closed)
            r.unbind("<Control-c>"); e.event_generate("<Control-c>"); print(closed)
            r.event_add("<<Copy>>", "<F5>"); e.insert(0, "xy"); e.selection_range(0, 1)
            e.event_generate("<F5>"); print(r.clipboard_get(), "<Key-F5>" in r.event_info("<<Copy>>"))
            """)
        self.assertEqual((rc, out), (0, "'' abc abc\napp\n[]\n[1]\nx True\n"), err)

    def test_text_window(self):
        rc, out, err = run("""
            import tuitkinter as tk
            r = tk.Tk(); t = tk.Text(r, width=30, height=4); t.pack(); t.insert("end", "a b")
            b = tk.Button(t, text="go", command=lambda: print("pressed")); t.window_create("1.2", window=b, padx=1)
            made = []
            def make():
                made.append(tk.Label(t, text="L")); return str(made[-1])
            t.window_create("end", create=make, stretch=1); r.update()
            print(t.window_names() == (str(b), str(made[0])), t.index(b), t.window_cget("1.2", "padx"), len(t.window_configure("1.2")))
            print(t.get("1.0", "end-1c"), t.dump("1.0", "1.3", window=True) == [("window", str(b), "1.2")], b.winfo_ismapped())
            b.invoke(); t.window_configure("1.2", window=""); print(b.winfo_manager() == "", t.window_cget("1.2", "window") == "")
            t.delete("1.0", "end"); print(made[0].winfo_exists(), b.winfo_exists())
            """)
        self.assertEqual((rc, out), (0, "True 1.2 1 6\na b True 1\npressed\nTrue True\n0 1\n"), err)

    def test_colorchooser(self):
        rc, out, err = run("""
            import tuitkinter as tk
            from tuitkinter import colorchooser
            r = tk.Tk(); r.update()
            def keys(*names):
                def send():
                    r.update()
                    for n in names: r.eval("event generate [focus] " + n); r.update()
                r.after(10, send)
            keys("<Return>"); print(colorchooser.askcolor((1, 2, 3), title="T"))
            keys("<Escape>"); print(colorchooser.askcolor("red"))
            keys("<Home>", "<Prior>", "<Return>"); print(colorchooser.askcolor(parent=r))
            """)
        self.assertEqual((rc, out), (0, "((1, 2, 3), '#010203')\n(None, None)\n((255, 255, 255), '#ffffff')\n"), err)

    def test_option_database(self):
        rc, out, err = run("""
            import tuitkinter as tk
            r = tk.Tk(); r.option_add("*Label.background", "#102030"); r.option_add("*Entry.width", 7)
            r.option_add("*Font", "TkFixedFont", "startupFile")
            l = tk.Label(r); e = tk.Entry(r); print(l["background"], e["width"], l["font"], r.option_get("nosuch", "NoSuch") == "")
            class Panel(tk.Frame):
                def __init__(self, master): super().__init__(master, class_="Panel")
            r.option_add("*Panel.borderWidth", 1); print(Panel(r)["borderwidth"], tk.Frame(r)["borderwidth"], r.option_get("background", "Background") == "")
            r.option_clear(); print(tk.Entry(r)["width"])
            """)
        self.assertEqual((rc, out), (0, "#102030 7 TkFixedFont True\n1 0 True\n20\n"), err)

    def test_message_and_sizegrip(self):
        rc, out, err = run("""
            import tuitkinter as tk
            from tuitkinter import ttk
            r = tk.Tk(); m = tk.Message(r, text="aaa bbb ccc", width=7); m.pack(); r.update()
            print(m.winfo_reqwidth(), m.winfo_reqheight(), m["aspect"], m.winfo_class())
            t = tk.Toplevel(r); t.geometry("20x5+3+3"); t.maxsize(25, 9); g = ttk.Sizegrip(t); g.pack(side="right", anchor="se"); r.update()
            x, y = g.winfo_rootx(), g.winfo_rooty()
            r.eval(f"tuitk::inject press 1 {x} {y}; tuitk::inject motion {x+3} {y+2}; tuitk::inject release 1 {x+3} {y+2}")
            r.update(); print(t.geometry(), t.maxsize(), g.winfo_class())
            """)
        self.assertEqual((rc, out), (0, "7 2 150 Message\n23x7+3+3 (25, 9) TSizegrip\n"), err)

    def test_scrolledtext(self):
        out = gui("""
            t = scrolledtext.ScrolledText(root, width=20, height=4)
            t.pack()
            t.insert("1.0", "\\n".join("line %d" % i for i in range(20)))
            t.tag_configure("b", foreground="red")
            t.tag_add("b", "1.0", "1.4")
            t.see("end")
            root.update()
            print(t.index("end-1c"), t.tag_ranges("b")[0], t.search("line 7", "1.0"), t.yview()[1])
            """)
        self.assertEqual(out, "20.7 1.0 8.0 1.0\n")

    def test_photoimage_and_font(self):
        out = gui("""
            p = tk.PhotoImage(width=4, height=2)
            p.put("#ff0000", to=(0, 0, 4, 2))
            print(p.width(), p.get(1, 1), p.zoom(2).width())
            f = font.Font(family="x", size=10, weight="bold")
            print(f.actual("weight"), f.measure("あa") > 0, "TkDefaultFont" in font.names())
            """)
        self.assertEqual(out, "4 (255, 0, 0) 8\nbold True True\n")

    def test_after_and_threads(self):
        out = gui("""
            import threading, queue
            q = queue.Queue()
            def poll():
                try:
                    print(q.get_nowait())
                    root.destroy()
                except queue.Empty:
                    root.after(10, poll)
            threading.Thread(target=lambda: (root.event_generate("<<Foo>>"), q.put("done"))).start()
            root.bind("<<Foo>>", lambda e: print("foo"))
            root.after(10, poll)
            root.mainloop()
            """)
        self.assertEqual(out, "foo\ndone\n")

    def test_second_root_after_destroy(self):
        out = gui("""
            root.destroy()
            r = tk.Tk()
            tk.Label(r, text="again").pack()
            r.update()
            print([s for s in map(str.strip, r.tk.splitlist(r.tk.call("tuitk::screen"))) if s])
            """)
        self.assertEqual(out, "['again']\n")


if __name__ == "__main__":
    unittest.main()
