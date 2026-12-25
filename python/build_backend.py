"""tuitkinterのwheelとsdistを作る。pipやpython -m buildから呼ばれる(PEP 517)ほか、make wheelとmake sdistからも使う。

Pythonの拡張モジュールは無く、Tclの拡張だけなので、wheelはPythonの版によらず、環境ごとに1つで済む。
wheelが合わない環境(MSYS2版のPythonなど)は、sdistからmakeでビルドする。
"""
import base64
import gzip
import hashlib
import io
import os
import re
import subprocess
import sys
import sysconfig
import tarfile
import tempfile
import zipfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PACKAGE = os.path.join(ROOT, "build", "python", "tuitkinter")
LICENSES = ("LICENSE", "thirdparty/LICENSE-tk.txt")
# sdistに入れるもの。拡張のビルドに要る物だけで、デザイナーやテストは入れない。
SDIST_FILES = ("Makefile", "pyproject.toml", "README.md") + LICENSES
SDIST_DIRS = ("include", "src", "python")
# wheelに入れるTclの拡張。Tcl 8.6用と、Tcl 9用(名前に9を付ける)。作ってあるものだけを入れる
EXTENSIONS = ("libtuitk.so", "libtuitk9.so", "tuitk.dll", "tuitk9.dll")


def _read(path):
    with open(os.path.join(ROOT, path), encoding="utf-8") as f:
        return f.read()


def _version():
    return re.search(r'TUITK_VERSION "([^"]+)"', _read("include/tuitk.h")).group(1)


def _metadata():
    return ("Metadata-Version: 2.1\n"
            "Name: tuitkinter\n"
            "Version: %s\n"
            "Summary: Run Tkinter programs in the terminal\n"
            "License: MIT\n"
            "Requires-Python: >=3.8\n"
            "Classifier: License :: OSI Approved :: MIT License\n"
            "Classifier: Environment :: Console\n"
            "Classifier: Programming Language :: Python :: 3\n"
            "Description-Content-Type: text/markdown\n"
            "\n%s") % (_version(), _read("python/README.md"))


def _linux_tag(library, platform):
    """要求するglibcの版から、manylinuxの名前を決める。分からなければ、この環境専用にする。"""
    try:
        out = subprocess.run(["objdump", "-T", library], check=True, capture_output=True, text=True).stdout
    except (OSError, subprocess.CalledProcessError):
        return platform
    versions = [(int(a), int(b)) for a, b in re.findall(r"\(?GLIBC_(\d+)\.(\d+)", out)]
    if not versions:         # muslなど
        musl = _musl_version()
        return "musllinux_%d_%d_%s" % (*musl, platform.partition("_")[2]) if musl else platform
    return "manylinux_%d_%d_%s" % (*max(max(versions), (2, 17)), platform.partition("_")[2])


def _musl_version():
    """muslの版(1, 2のような組)。muslでなければNone。muslのlddは、引数なしで動かすと版を出す。"""
    try:
        p = subprocess.run(["ldd"], capture_output=True, text=True)
    except OSError:
        return None
    found = re.search(r"^musl libc.*\n\s*Version (\d+)\.(\d+)", p.stdout + p.stderr, re.M)
    return (int(found.group(1)), int(found.group(2))) if found else None


def _mac_tag(library):
    """作った共有ライブラリのCPUと、動く最も古いmacOSの版から、wheelの環境名を決める。"""
    archs = subprocess.run(["lipo", "-archs", library], check=True, capture_output=True, text=True).stdout.split()
    arch = "universal2" if {"x86_64", "arm64"} <= set(archs) else archs[0]
    load = subprocess.run(["otool", "-l", library], check=True, capture_output=True, text=True).stdout
    found = re.search(r"\bminos (\d+)\.(\d+)", load) or re.search(r"LC_VERSION_MIN_MACOSX.*?\bversion (\d+)\.(\d+)", load, re.S)
    major, minor = (int(found.group(1)), int(found.group(2))) if found else (11, 0)
    return "macosx_%d_%d_%s" % (major, 0 if major >= 11 else minor, arch)


def _platforms():
    """このOSで作れるwheelの環境名。最初のものが、今のPython用。"""
    platform = sysconfig.get_platform().replace("-", "_").replace(".", "_")
    libraries = [os.path.join(PACKAGE, n) for n in sorted(os.listdir(PACKAGE)) if n in EXTENSIONS]
    if not libraries:
        raise RuntimeError("no extension in %s: run make python first" % PACKAGE)
    if sys.platform == "darwin":
        return [_mac_tag(libraries[0])]
    if os.name != "nt":
        if not platform.startswith("linux_"):
            raise RuntimeError("tuitkinter does not support %s" % platform)
        # 拡張が2つあるときは、要求するglibc(musl)の版が新しい方に合わせる。manylinux_2_17_x86_64の(2, 17)で比べる
        tags = [_linux_tag(library, platform) for library in libraries]
        return [max(tags, key=lambda t: tuple(map(int, t.split("_")[1:3])) if t.startswith(("manylinux_", "musllinux_"))
                    else (0, 0))]
    # DLLは同じで、pipが見る環境名だけが違う。
    tags = [platform, "win_amd64"]
    return tags[:1] if platform == "win_amd64" or not platform.startswith("mingw_x86_64") else tags


def _library(path):
    """デバッグ情報を除いた中身。"""
    with tempfile.TemporaryDirectory() as d:
        out = os.path.join(d, "out")
        try:
            # macOSのstripは、外から使う記号を残すのに-xを使う
            args = ["-x"] if sys.platform == "darwin" else ["--strip-unneeded"]
            subprocess.run(["strip", *args, "-o", out, path], check=True)
        except (OSError, subprocess.CalledProcessError):
            out = path
        with open(out, "rb") as f:
            return f.read()


def _write(directory, platform):
    info = "tuitkinter-%s.dist-info" % _version()
    files = {}
    for name in sorted(os.listdir(PACKAGE)):
        path = os.path.join(PACKAGE, name)
        if name.endswith(".py"):
            with open(path, "rb") as f:
                files["tuitkinter/" + name] = f.read()
        elif name in EXTENSIONS:
            files["tuitkinter/" + name] = _library(path)
    files[info + "/METADATA"] = _metadata().encode()
    files[info + "/WHEEL"] = ("Wheel-Version: 1.0\nGenerator: tuitkinter\nRoot-Is-Purelib: false\n"
                              "Tag: py3-none-%s\n" % platform).encode()
    for path in LICENSES:
        files[info + "/licenses/" + os.path.basename(path)] = _read(path).encode()
    record = "".join("%s,sha256=%s,%d\n" % (
        name, base64.urlsafe_b64encode(hashlib.sha256(data).digest()).rstrip(b"=").decode(), len(data))
        for name, data in files.items())
    files[info + "/RECORD"] = (record + info + "/RECORD,,\n").encode()

    os.makedirs(directory, exist_ok=True)
    name = "tuitkinter-%s-py3-none-%s.whl" % (_version(), platform)
    with zipfile.ZipFile(os.path.join(directory, name), "w", zipfile.ZIP_DEFLATED) as z:
        for path, data in files.items():
            entry = zipfile.ZipInfo(path, (2020, 1, 1, 0, 0, 0))
            entry.external_attr = (0o755 if path.endswith((".so", ".dll")) else 0o644) << 16
            entry.compress_type = zipfile.ZIP_DEFLATED
            z.writestr(entry, data)
    return name


def _sdist_files():
    files = list(SDIST_FILES)
    for top in SDIST_DIRS:
        for d, dirs, names in os.walk(os.path.join(ROOT, top)):
            dirs[:] = sorted(n for n in dirs if n != "__pycache__")
            rel = os.path.relpath(d, ROOT).replace(os.sep, "/")
            files += [rel + "/" + n for n in sorted(names) if n.endswith((".c", ".h", ".py", ".md"))]
    return files


def build_sdist(sdist_directory, config_settings=None):
    base = "tuitkinter-%s" % _version()

    def add(z, path, data):
        entry = tarfile.TarInfo(base + "/" + path)
        entry.size, entry.mode, entry.mtime = len(data), 0o644, 1577836800  # 2020-01-01、作り直しても同じ中身にする
        z.addfile(entry, io.BytesIO(data))

    os.makedirs(sdist_directory, exist_ok=True)
    name = base + ".tar.gz"
    with open(os.path.join(sdist_directory, name), "wb") as f, \
            gzip.GzipFile(fileobj=f, mode="wb", mtime=0) as gz, \
            tarfile.open(fileobj=gz, mode="w", format=tarfile.PAX_FORMAT) as z:
        for path in _sdist_files():
            with open(os.path.join(ROOT, path), "rb") as src:
                add(z, path, src.read())
        add(z, "PKG-INFO", _metadata().encode())
    return name


def build_wheel(wheel_directory, config_settings=None, metadata_directory=None):
    subprocess.run([os.environ.get("MAKE", "make"), "python"], cwd=ROOT, check=True, stdout=sys.stderr)
    return _write(wheel_directory, _platforms()[0])


if __name__ == "__main__":
    if sys.argv[1:2] == ["--sdist"]:
        print(os.path.join(sys.argv[2], build_sdist(sys.argv[2])))
        sys.exit()
    for tag in _platforms():
        print(os.path.join(sys.argv[1], _write(sys.argv[1], tag)))
