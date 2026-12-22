"""コード生成。画面が属するプロジェクト(*.tkproj.json)を探し、tk-designerのコマンドtkdを呼ぶ。"""
import glob
import json
import os
import re
import shutil
import subprocess

from tkui import TkuiError

LANGUAGES = (("python", "Python"), ("cpp", "C++"), ("zig", "Zig"), ("tcl", "Tcl"))
HELP = """コード生成には、tk-designerのコマンドtkdとNode.js 24以上が必要です。
環境変数TKDに、tkdか、tk-designerのpackages/cli/dist/cli.jsの場所を設定してください。"""


def command():
    """tkdの起動のしかた。無ければTkuiError"""
    tkd = os.environ.get("TKD") or shutil.which("tkd")
    if not tkd:
        raise TkuiError(HELP)
    if not os.path.isfile(tkd):
        raise TkuiError(f"TKDのファイルがありません: {tkd}")
    if not tkd.endswith((".js", ".mjs")):
        return [tkd]
    node = shutil.which("node")
    if not node:
        raise TkuiError(HELP)
    return [node, tkd]


def find_project(screen):
    """画面が属するプロジェクト。画面のフォルダから上へ探す。無ければNone"""
    screen = os.path.abspath(screen)
    folder = os.path.dirname(screen)
    for _ in range(6):
        for path in sorted(glob.glob(os.path.join(glob.escape(folder), "*.tkproj.json"))):
            try:
                with open(path, encoding="utf-8-sig") as f:
                    screens = json.load(f)["screens"]
                if any(os.path.normcase(os.path.normpath(os.path.join(folder, s))) == os.path.normcase(screen)
                       for s in screens):
                    return path
            except (OSError, ValueError, KeyError, TypeError):
                continue        # 壊れたプロジェクトは飛ばす
        if os.path.dirname(folder) == folder:
            break
        folder = os.path.dirname(folder)
    return None


def create_project(document, languages):
    """画面1つのプロジェクトを、画面と同じフォルダに作る"""
    screen = os.path.basename(document.path)
    name = screen[:-len(".tkui.json")] if screen.endswith(".tkui.json") else os.path.splitext(screen)[0]
    path = os.path.join(os.path.dirname(os.path.abspath(document.path)), name + ".tkproj.json")
    data = {"formatVersion": 1, "codegen": {"commentLocale": "ja", **{k: {} for k in languages}}}
    if document.root["class"] == "tk.Tk":
        data["mainScreen"] = screen
    data["screens"] = [screen]
    try:
        with open(path, "x", encoding="utf-8", newline="\n") as f:      # あるファイルは上書きしない
            f.write(json.dumps(data, ensure_ascii=False, indent=2) + "\n")
    except OSError as e:
        raise TkuiError(str(e)) from None
    return path


def run(project, screen, force=False):
    """画面のコードを生成し、(終了コード, 出力)を返す。2は、生成した部分が手で変えられていて止まったことを表す"""
    args = command() + ["generate", os.path.abspath(project), "--screen", os.path.abspath(screen), "--locale", "ja"]
    try:
        p = subprocess.run(args + ["--force"] * force, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE,
                           stderr=subprocess.STDOUT, timeout=60, encoding="utf-8", errors="replace")
    except (OSError, subprocess.TimeoutExpired) as e:
        raise TkuiError(f"tkdを実行できません: {e}") from None
    return p.returncode, p.stdout.strip()


def class_name(base):
    """"main_window" → "MainWindow"。tk-designerのtoClassNameと同じ決め方"""
    name = "".join(p[:1].upper() + p[1:] for p in re.split(r"[^A-Za-z0-9]+", base) if p)
    if not name:
        return "MainWindow"
    return "Ui" + name if name[0].isdigit() else name


def targets(project, screen):
    """画面の処理を書くファイルの[(言語, 絶対パス, クラス名)]。tk-designerのscreenTargetsと同じ決め方"""
    try:
        with open(project, encoding="utf-8-sig") as f:
            codegen = json.load(f).get("codegen") or {}
    except (OSError, ValueError, AttributeError) as e:
        raise TkuiError(f"{project}: {e}") from None
    folder = os.path.dirname(os.path.abspath(project))
    base = os.path.basename(screen)
    base = base[:-len(".tkui.json")] if base.endswith(".tkui.json") else base[:-5] if base.endswith(".json") else base
    screen_dir = os.path.dirname(os.path.relpath(os.path.abspath(screen), folder))
    result = []
    for language, key, extension in (("python", "dir", ".py"), ("cpp", "sourceDir", ".cpp"), ("zig", "dir", ".zig"),
                                     ("tcl", "dir", ".tcl")):
        settings = codegen.get(language)
        if isinstance(settings, dict):
            path = os.path.join(folder, settings.get(key) or screen_dir, base + extension)
            result.append((language, os.path.normpath(path), class_name(base)))
    return result


def find_handler(text, language, name, owner):
    """処理の本体の最初の行(1始まり)。無ければNone。tk-designerのfindHandlerと同じ規則で探す"""
    name, owner = re.escape(name), re.escape(owner)
    pattern = {"python": rf"^\s*def\s+{name}\s*\(", "cpp": rf"\b{owner}::{name}\s*\(",
               "zig": rf"^\s*(?:pub\s+)?fn\s+{name}\s*\(", "tcl": rf"^\s*method\s+{name}\s"}[language]
    lines = text.splitlines()
    start = next((i for i, line in enumerate(lines) if re.search(pattern, line)), None)
    if start is None:
        return None
    opened = start
    while opened < len(lines) and not (re.search(r":\s*(#.*)?$", lines[opened]) if language == "python"
                                       else "{" in lines[opened]):
        opened += 1
    return opened + 2 if opened + 1 < len(lines) else start + 1
