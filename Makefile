# tktui -- 使い方は README.md を参照
#
#   make            ライブラリとtuishをビルドする
#   make test       自動テストを実行する
#   make python     Pythonのtkinterを端末に表示するパッケージを作る(make python-testでテスト)
#   make wheel      pipで入れられるパッケージをdist/に作る
#   make SAN=1      AddressSanitizer / UndefinedBehaviorSanitizer付き(出力先はbuild/make-san)
#
# Windowsでは MSYS2 の mingw64 シェルから同じ手順で使う。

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

ifeq ($(OS),Windows_NT)
  PLATFORM = win32
  SCREEN   = console
  EXE      = .exe
else
  PLATFORM = posix
  SCREEN   = ansi
  EXE      =
endif

SRC = $(wildcard src/*.c) $(wildcard src/widgets/*.c) \
      src/backend/backend_$(SCREEN).c src/backend/backend_headless.c src/backend/backend_web.c \
      src/backend/vtin.c src/backend/vtout.c \
      src/platform/platform_$(PLATFORM).c
OBJ = $(SRC:%.c=$(BUILD)/%.o)
LIB = $(BUILD)/libtktui.a
TUISH = $(BUILD)/tuish$(EXE)

all: $(LIB) $(TUISH) $(BUILD)/hello$(EXE)

$(LIB): $(OBJ)
	rm -f $@
	$(AR) rcs $@ $^

$(TUISH): $(BUILD)/app/tuish.o $(LIB)
	$(CC) $(LDFLAGS) -o $@ $^ $(TCL_LIBS) -lm

$(BUILD)/hello$(EXE): $(BUILD)/example/hello.o $(LIB)
	$(CC) $(LDFLAGS) -o $@ $^ $(TCL_LIBS) -lm

$(BUILD)/%.o: %.c
	@mkdir -p $(@D)
	$(CC) $(WARN) $(CFLAGS) -Iinclude $(TCL_CFLAGS) -MMD -MP -c -o $@ $<

test: $(TUISH)
	TKTUI_BACKEND=headless TKTUI_SIZE=80x24 $(TUISH) test/all.tcl

# 保存した画面(test/snapshots)を、今の画面で書き直す。意図した見た目の変更のあとで使い、git diffで確かめる
snapshot-update: $(TUISH)
	TKTUI_SNAPSHOT_UPDATE=1 TKTUI_BACKEND=headless TKTUI_SIZE=80x24 $(TUISH) test/all.tcl snapshot.test

# 保存した画面と、違った画面(build/snapshots)をHTMLで見る: build/snapshots/index.html
snapshot-html: $(TUISH)
	TKTUI_BACKEND=headless $(TUISH) tools/snapshot_html.tcl test/snapshots build/snapshots

# Tclのloadで読み込める拡張(stubを使い、読み込んだ側のTclで動く)と、それを使うPythonのパッケージ。
# stubを使うとTclのヘッダが-pedanticの警告を出すので、ここでは付けない。
PYTHON ?= python3
PY_OUT = build/python/tktuiinter
EXT_CFLAGS = -std=c99 -Wall -Wextra -fPIC -fvisibility=hidden -DTKTUI_BUILD_SHARED -DUSE_TCL_STUBS
ifeq ($(OS),Windows_NT)
  EXT = $(PY_OUT)/tktui.dll
  EXT_LIBS ?= -ltclstub86 -static-libgcc
else
  EXT = $(PY_OUT)/libtktui.so
  EXT_LIBS ?= -ltclstub8.6 -lm
endif

python: $(EXT)
	cp python/tktuiinter/*.py $(PY_OUT)/

python-test: python
	$(PYTHON) test/test_python.py
	$(PYTHON) test/test_designer.py

# このOSで使えるwheelを dist/ に作る(WindowsではMSYS2版とpython.org版の2つ)
wheel: python
	$(PYTHON) python/build_backend.py dist

$(EXT): $(SRC) $(wildcard src/*.h src/*/*.h include/*.h)
	@mkdir -p $(PY_OUT)
	$(CC) -shared $(CFLAGS) $(EXT_CFLAGS) -Iinclude $(TCL_CFLAGS) -o $@ $(SRC) $(EXT_LIBS)

clean:
	rm -rf $(BUILD) build/python dist

-include $(OBJ:.o=.d) $(BUILD)/app/tuish.d $(BUILD)/example/hello.d

.PHONY: all test clean python python-test wheel snapshot-update snapshot-html
