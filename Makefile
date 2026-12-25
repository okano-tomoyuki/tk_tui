# tuitk -- 使い方は README.md を参照
#
#   make            ライブラリとtuishをビルドする
#   make test       自動テストを実行する
#   make python     Pythonのtkinterを端末に表示するパッケージを作る(make python-testでテスト)
#   make python-tcl9  Tcl 9のtkinter用の拡張も作る(Tcl 9の公式のソースを取ってくる)
#   make wheel      pipで入れられるパッケージをdist/に作る(make sdistでソースのパッケージ)
#   make format     Cのソースをclang-formatで整える(make format-checkで確かめるだけ)
#   make SAN=1      AddressSanitizer / UndefinedBehaviorSanitizer付き(出力先はbuild/make-san)
#
# Windowsでは MSYS2 の mingw64 シェルから同じ手順で使う。macOSでは Homebrew の tcl-tk@8 を使う
# (PKG_CONFIG_PATH="$(brew --prefix tcl-tk@8)/lib/pkgconfig")。

CC      ?= cc
AR      ?= ar
PKGCONF ?= pkg-config
TCL_PC  ?= tcl

CFLAGS  ?= -O2 -g
WARN     = -std=c99 -pedantic -Wall -Wextra
BUILD   ?= build/make

ifeq ($(SAN),1)
  BUILD  := $(BUILD)-san
  CFLAGS += -O1 -fsanitize=address,undefined -fno-omit-frame-pointer
  LDFLAGS += -fsanitize=address,undefined
endif

TCL_CFLAGS    := $(shell $(PKGCONF) --cflags $(TCL_PC))
TCL_LIBS      := $(shell $(PKGCONF) --libs $(TCL_PC))
# stubのライブラリを探す場所。HomebrewのTcl(macOS)のように、標準でない場所にあるとき要る
TCL_LIBDIR    := $(shell $(PKGCONF) --libs-only-L $(TCL_PC))

ifeq ($(OS),Windows_NT)
  PLATFORM = win32
  SCREEN   = console
  EXE      = .exe
  SYS_LIBS = -ladvapi32
else
  PLATFORM = posix
  SCREEN   = ansi
  EXE      =
endif

SRC = $(wildcard src/*.c) $(wildcard src/widgets/*.c) \
      src/backend/backend_$(SCREEN).c src/backend/backend_headless.c src/backend/backend_web.c \
      src/backend/vtin.c src/backend/vtout.c \
      src/platform/platform_$(PLATFORM).c src/platform/ipc_$(PLATFORM).c
OBJ = $(SRC:%.c=$(BUILD)/%.o)
LIB = $(BUILD)/libtuitk.a
TUISH = $(BUILD)/tuish$(EXE)

all: $(LIB) $(TUISH) $(BUILD)/hello$(EXE)

$(LIB): $(OBJ)
	rm -f $@
	$(AR) rcs $@ $^

$(TUISH): $(BUILD)/app/tuish.o $(LIB)
	$(CC) $(LDFLAGS) -o $@ $^ $(TCL_LIBS) $(SYS_LIBS) -lm

$(BUILD)/hello$(EXE): $(BUILD)/example/hello.o $(LIB)
	$(CC) $(LDFLAGS) -o $@ $^ $(TCL_LIBS) $(SYS_LIBS) -lm

$(BUILD)/%.o: %.c
	@mkdir -p $(@D)
	$(CC) $(WARN) $(CFLAGS) -Iinclude $(TCL_CFLAGS) -MMD -MP -c -o $@ $<

test: $(TUISH)
	TUITK_BACKEND=headless TUITK_SIZE=80x24 $(TUISH) test/all.tcl

# 保存した画面(test/snapshots)を、今の画面で書き直す。意図した見た目の変更のあとで使い、git diffで確かめる
snapshot-update: $(TUISH)
	TUITK_SNAPSHOT_UPDATE=1 TUITK_BACKEND=headless TUITK_SIZE=80x24 $(TUISH) test/all.tcl snapshot.test

# 保存した画面と、違った画面(build/snapshots)をHTMLで見る: build/snapshots/index.html
snapshot-html: $(TUISH)
	TUITK_BACKEND=headless $(TUISH) tools/snapshot_html.tcl test/snapshots build/snapshots

# Tclのloadで読み込める拡張(stubを使い、読み込んだ側のTclで動く)と、それを使うPythonのパッケージ。
# stubを使うとTclのヘッダが-pedanticの警告を出すので、ここでは付けない。
# 拡張は、作ったときのTclの主版(8か9)でしか読み込めないので、Tcl 9用は名前に9を付ける(libtuitk9.so、tuitk9.dll)。
# pythonはpkg-configのTclで1つ作る。python-tcl9は、Tcl 9の公式のソースから要る部分だけを取ってきて、Tcl 9用を作る
# (Tcl 9のパッケージが無い環境でも、wheelに両方を入れるため)。
PYTHON ?= python3
PY_OUT = build/python/tuitkinter
EXT_CFLAGS = -std=c99 -Wall -Wextra -fPIC -fvisibility=hidden -DTUITK_BUILD_SHARED -DUSE_TCL_STUBS
TCL_MAJOR := $(firstword $(subst ., ,$(shell $(PKGCONF) --modversion $(TCL_PC))))
ifeq ($(TCL_MAJOR),9)
  EXT_SUFFIX = 9
  EXT_STUB  ?= $(filter -ltclstub%,$(TCL_LIBS))
else
  EXT_SUFFIX =
endif
ifeq ($(OS),Windows_NT)
  EXT  = $(PY_OUT)/tuitk$(EXT_SUFFIX).dll
  EXT9 = $(PY_OUT)/tuitk9.dll
  EXT_STUB ?= -ltclstub86
  EXT_SYS = -static-libgcc
  TCL9_PLATFORM = win
else
  EXT  = $(PY_OUT)/libtuitk$(EXT_SUFFIX).so
  EXT9 = $(PY_OUT)/libtuitk9.so
  EXT_STUB ?= -ltclstub8.6
  EXT_SYS = -lm
  TCL9_PLATFORM = unix
endif
EXT_LIBS ?= $(EXT_STUB) $(EXT_SYS)

# Tcl 9の公式のソース(tools/fetch_tcl9.pyが取ってきて、SHA-256を確かめる)
TCL9_VERSION = 9.0.4
TCL9_SHA256  = d0aed49230bc02a65c1e0229e65f34590a4b037ec40d546f32573b467f7551ea
TCL9_DIR     = build/tcl9
TCL9_SRC     = $(TCL9_DIR)/tcl$(TCL9_VERSION)
TCL9_CFLAGS  = -I$(TCL9_SRC)/generic -I$(TCL9_SRC)/$(TCL9_PLATFORM)
TCL9_STUB    = $(TCL9_DIR)/libtclstub.a

python: $(EXT)
	cp python/tuitkinter/*.py $(PY_OUT)/

# pkg-configのTclが9なら、pythonで作るものがTcl 9用なので、それを使う
ifeq ($(TCL_MAJOR),9)
python-tcl9: python
else
python-tcl9: $(EXT9)
	cp python/tuitkinter/*.py $(PY_OUT)/

$(TCL9_SRC)/generic/tcl.h:
	$(PYTHON) tools/fetch_tcl9.py $(TCL9_VERSION) $(TCL9_SHA256) $(TCL9_DIR)

$(TCL9_STUB): $(TCL9_SRC)/generic/tcl.h
	for f in tclStubLib tclTomMathStubLib tclOOStubLib; do \
	  $(CC) $(CFLAGS) -fPIC $(TCL9_CFLAGS) -I$(TCL9_SRC)/libtommath -c -o $(TCL9_DIR)/$$f.o $(TCL9_SRC)/generic/$$f.c || exit 1; \
	done
	rm -f $@
	$(AR) rcs $@ $(TCL9_DIR)/tclStubLib.o $(TCL9_DIR)/tclTomMathStubLib.o $(TCL9_DIR)/tclOOStubLib.o

$(EXT9): $(SRC) $(wildcard src/*.h src/*/*.h include/*.h) $(TCL9_STUB)
	@mkdir -p $(PY_OUT)
	$(CC) -shared $(CFLAGS) $(EXT_CFLAGS) -Iinclude $(TCL9_CFLAGS) -o $@ $(SRC) $(TCL9_STUB) $(EXT_SYS) $(SYS_LIBS)
endif

python-test: python
	$(PYTHON) test/test_python.py
	$(PYTHON) test/test_designer.py

# このOSで使えるwheelを dist/ に作る(WindowsではMSYS2版とpython.org版の2つ)。
# 先にmake python-tcl9をしておくと、Tcl 9用の拡張も入る
wheel: python
	$(PYTHON) python/build_backend.py dist

# 文書のGIF(docs/images)を、docs/tapesの台本からvhsで撮り直す。vhs、ttyd、ffmpeg(attach.tapeにはtmuxも)が要る
demo-gifs: all python
	for t in docs/tapes/*.tape; do vhs $$t || exit 1; done

# wheelが合わない環境(MSYS2版のPythonなど)向けに、ビルドに要るソースだけをまとめて dist/ に作る
sdist:
	$(PYTHON) python/build_backend.py --sdist dist

$(EXT): $(SRC) $(wildcard src/*.h src/*/*.h include/*.h)
	@mkdir -p $(PY_OUT)
	$(CC) -shared $(CFLAGS) $(EXT_CFLAGS) -Iinclude $(TCL_CFLAGS) -o $@ $(SRC) $(TCL_LIBDIR) $(EXT_LIBS) $(SYS_LIBS)

# 整形の結果はclang-formatの版で変わるので、版を固定する。pip install clang-format==$(CLANG_FORMAT_VERSION)で入る。
# 整形しないファイルは.clang-format-ignoreに書く。
CLANG_FORMAT ?= clang-format
CLANG_FORMAT_VERSION = 23.1.8
FORMAT_SRC = $(shell git ls-files '*.c' '*.h')

format: format-version
	$(CLANG_FORMAT) -i $(FORMAT_SRC)

format-check: format-version
	$(CLANG_FORMAT) --dry-run -Werror $(FORMAT_SRC)

format-version:
	@$(CLANG_FORMAT) --version | grep -q 'version $(CLANG_FORMAT_VERSION)\b' || \
	  { echo "clang-format $(CLANG_FORMAT_VERSION) is required: pip install clang-format==$(CLANG_FORMAT_VERSION)" >&2; exit 1; }

clean:
	rm -rf $(BUILD) build/python build/tcl9 dist

-include $(OBJ:.o=.d) $(BUILD)/app/tuish.d $(BUILD)/example/hello.d

.PHONY: all test clean python python-tcl9 python-test wheel sdist demo-gifs format format-check format-version snapshot-update snapshot-html
