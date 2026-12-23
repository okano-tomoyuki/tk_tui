# tuitk

Tcl/Tkのコマンド体系を保ったまま、端末の中で動くTk互換ライブラリです(開発初期)。
X11やWaylandなどのGUI環境を必要としません。C99で書かれています。

```tcl
label .l -text "名前"
entry .e -textvariable name
button .b -text 挨拶 -command {tk_messageBox -message "こんにちは、$name さん"}
pack .l .e .b
```

```
                       ┌─ Info ───────────────[x]┐
                       │                         │
                       │  こんにちは、太郎 さん  │
                       │                         │
                       │       [   Ok   ]        │
                       │                         │
                       └─────────────────────────┘
```

Tcl本体(libtcl)はそのまま使い、Tkだけを作り直しています。使えるウィジェットはまだ限られます。

- 対応: `frame` `labelframe` `toplevel` `label` `message` `button` `checkbutton` `radiobutton` `entry` `spinbox` `listbox` `scrollbar` `scale` `panedwindow` `text` `canvas` `menu` `menubutton`
- 対応(ttk): `frame` `labelframe` `label` `button` `checkbutton` `radiobutton` `entry` `combobox` `spinbox` `menubutton` `notebook` `panedwindow` `progressbar` `scale` `scrollbar` `separator` `sizegrip` `treeview`
- 画像: `image create photo`(PNG、GIF、PPM/PGM)と`image create bitmap`(XBM)
- フォント: `font`コマンドに対応。表示に出るのは太字・斜体・下線・取り消し線(暗い文字)だけで、書体と大きさは変わらない
- `ttk::style`: 色・文字飾り・余白などを反映(画像で描く部品は不可)。例は`example/style.tcl`
- 対応しない: canvasの`postscript`と`-stipple`、PillowのImageTk([代わりの書き方](#pillowの画像))

## ビルド

| 環境 | 必要なもの | 状況 |
|---|---|---|
| Linux (Ubuntu/Debian) | `sudo apt install build-essential pkg-config tcl-dev` | 動作確認済み |
| Windows (MSYS2 MINGW64) | gcc、make、pkgconf、tcl(CMakeを使うならcmakeも) | 動作確認済み |

```sh
make && make test                                  # 出力先は build/make
cmake -S . -B build/cmake && cmake --build build/cmake && ctest --test-dir build/cmake
```

`make SAN=1 test`でAddressSanitizer付きのテストを実行します。pkg-configでのTclの名前が違う環境では、
`make TCL_PC=tcl86`のように指定します。

Cのソースの書式は`.clang-format`で決めています。clang-formatの版で整形の結果が変わるため、版を固定しています
(`pip install clang-format==23.1.8`)。`make format`で整え、`make format-check`で整っているかを確かめます。
表のように並べた初期化子は、`/* clang-format off */`と`/* clang-format on */`で囲みます。

`make test`は、代表的な画面を丸ごと保存したもの(`test/snapshots`)とも比べます。見た目を意図して変えたときは、
`make snapshot-update`で保存し直し、`git diff`で変わった所を確かめてください。`make snapshot-html`で、
保存した画面と、違った画面を並べたHTML(`build/snapshots/index.html`)ができます。

## 使い方

スクリプトは、`wish`の代わりに`tuish`で実行します。

```sh
build/make/tuish example/widgets.tcl     # ウィジェット一覧
build/make/tuish example/explorer.tcl .  # ファイルの閲覧(タブとツリー)
build/make/tuish example/image.tcl a.png # 画像の表示
build/make/tuish example/canvas.tcl      # 時計と、ドラッグで動かせる図形
build/make/tuish example/windows.tcl     # 窓の移動・最大化・最小化とタスクバー
```

スクリプトはUTF-8で書いてください。Windowsでは、コマンドプロンプト、Windows Terminal、MSYS2の端末(mintty)から
実行できます。Git Bashは既定でコンソールを使わずにプログラムを動かすので、`winpty build/make/tuish.exe app.tcl`のように
winptyを通すか、環境変数`MSYS=enable_pcon`を指定してください。環境変数`TUITK_CONSOLE=new`を指定すると、
コンソールでない端末から起動したときに、別のコンソールの窓を開いてそこに表示します。
`tcl86.dll`が見つからないと言われたら、MSYS2の`mingw64/bin`をPATHに加えてください。

Linuxでは、xterm互換の端末(たいていの端末、tmux、Windows Terminalなど)で動きます。色数は自動で判別します。
違う場合は、環境変数`TUITK_COLORS`に`truecolor` `256` `16` `8` `0`のどれかを指定してください。
罫線や「○」などの曖昧な幅の文字を2桁で表示する端末の設定にも、画面を開くときに問い合わせて合わせます
(枠などはASCIIの文字で描きます)。うまくいかないときは、環境変数`TUITK_AMBIGUOUS`に`1`か`2`を指定してください。

コピーしたもの(`clipboard`)は、OSのクリップボードにも入ります。Linuxなどでは端末を通して書くので(OSC 52)、
対応する端末でだけ有効です。tmuxの中では`set -g set-clipboard on`が要ります。端末の貼り付け操作(Ctrl+Shift+Vなど)は、
改行を含めて1回の貼り付けとして入ります。

端末へ画面を送るのは、毎秒60回までです。環境変数`TUITK_MAX_FPS`で変えられます(0なら上限なし)。

画面を使っている間に標準出力や標準エラー出力へ書いたもの(`puts`、`printf`、子プロセスの出力など)は、
画面を閉じてから表示されます。出力を見ながらデバッグしたいときは、環境変数`TUITK_OUTPUT=pass`で直接書けます
(画面は乱れます)。

Tabで移動、SpaceかEnterで実行、F10でメニュー、Ctrl+CかAlt+F4で手前の窓を閉じます。
窓(最初の窓`.`と`toplevel`)は、題名の行のドラッグで動き、右端・下端・右下の角の枠のドラッグで大きさが変わります(`wm resizable`で禁止できます)。
題名の行の右端の`[_]`で最小化、`[^]`で最大化(`[v]`で元に戻す)、`[x]`で閉じます。題名の行のダブルクリックでも最大化します。
最小化した窓があるときや、窓が2つ以上あるときは、端末の最下行にタスクバーが出ます。クリックで窓を切り替え、
F6とShift+F6でも順に移れます(`tuitk::taskbar on|off|auto`と環境変数`TUITK_TASKBAR`で、出し方を変えられます)。
最初の窓を端末いっぱいに出したいときは、環境変数`TUITK_ROOT`に`zoomed`(枠あり)か`fullscreen`(枠なし)を指定してください
(Pythonでは`python -m tuitkinter --root zoomed app.py`も使えます)。
文字列を選択しているときのCtrl+Cはコピーになります。アプリケーションがCtrl+Cを`bind`しているときは閉じません。
コピー・切り取り・貼り付けはCtrl+Insert、Shift+Delete、Shift+Insertでも行えます。`<<Copy>>` `<<Paste>>` `<<SelectAll>>` `<<Undo>>`などの
標準の仮想イベントにも対応し、`event add`で割り当てを変えられます(やり直しの`<<Redo>>`はCtrl+Yです。キーを区別できる端末では、Tkと同じCtrl+Shift+Zも使えます)。
`ttk::notebook::enableTraversal`を呼ぶと、Ctrl+PageUpとCtrl+PageDownでタブを切り替えられます。`text`の中ではTabが文字として入るため、
Ctrl+Tabで移動します。`scale`は矢印キーとHome・End、`spinbox`は上下キーで値を変えます。
マウスも使えます。`panedwindow`の境界を動かせるのはマウスだけです。

### ブラウザで表示する(試作)

環境変数`TUITK_BACKEND=web`を指定すると、端末の代わりにブラウザに表示します。起動すると、開くURLを標準エラー出力に書きます。

```sh
TUITK_BACKEND=web build/make/tuish example/widgets.tcl
# tuitk: open http://127.0.0.1:8080/?t=... in a browser
```

- URLには、起動のたびに作る合言葉が付いています。合言葉の無い接続は断ります。
- 待ち受けるのは、既定では自分のPC(`127.0.0.1:8080`)だけです。`TUITK_WEB=host:port`で変えられます
  (`0.0.0.0:8080`で他のPCから、番号を`0`にすると空いている番号)。暗号化はしないので、他のPCから使うときはSSHの
  トンネルなどを通してください。
- 同時につなげるのは1つだけです。別のブラウザからつなぐと、前の方は切れます。切れても、アプリケーションは動き続けます。
- 画面の大きさは、ブラウザの窓に合わせて変わります。日本語入力も使えます。
- `puts`や`print`の出力は、ブラウザではなく起動した端末に出ます。
- ブラウザが先に使うキー(Ctrl+W、Ctrl+Tなど)は届きません。クリップボードへのコピーは、ブラウザが許すとき
  (`localhost`か`https`)だけ有効です。

Pythonでも同じ環境変数で使えます。

### 画像

画像は8x16ピクセルを1文字分に縮め、1文字につき上下2色で表示します。`image width`や`get`などの値は
ピクセルのままです。比率は変えられます。また、小さなアイコンは色の印にしか見えないため、
代わりに表示する文字を指定できます。

```tcl
tuitk::imagecell 1 2              ;# 1ピクセルを半文字分にする(既定は 8 16)
image create photo save -file save.png
tuitk::imagetext save "保存"      ;# 画像の代わりにこの文字を表示する
button .b -image save
```

### ピクセルで書かれたスクリプト

大きさや位置の数値は、既定では文字数です(`-width 30`の`frame`は30桁)。ウィンドウ用にピクセルで書かれたスクリプトを動かすときは、
ウィジェットを作る前に換算の割合を指定します。

```tcl
tuitk::pixelcell 8 16                          ;# 8x16ピクセルを1文字分にする(既定は 1 1)
frame .f -width 200 -height 100                ;# 25桁x6行になる
```

`winfo width`やイベントの`%x`などもピクセルになります。`canvas`と画像の縮尺も同じ値に変わります。
文字数で指定したい所には、`-padx 1u`のように`u`を付けます。

### canvas

`canvas`の中だけは、ピクセル単位の座標をそのまま使えます。8x16ピクセルを1文字分として、斜めの線や円は点字、
水平・垂直の線は罫線、塗りつぶしは半文字単位の色で描きます。点字を表示できるフォントが必要です。

```tcl
canvas .c -width 200 -height 200               ;# 25桁x13行になる
.c create oval 10 10 190 190
.c bind all <Button-1> {puts "%x %y"}          ;# 座標はcanvasの単位(文字の中心)
tuitk::canvascell 4 8                          ;# 4x8ピクセルを1文字分にする(既定は 8 16)
```

canvasの`winfo width`と`winfo height`もピクセル単位です。`winfo reqwidth`や`winfo x`、ほかのウィジェットの大きさは文字単位のままです。

### Cからの利用

Cからは`Tk_Init`の代わりに`Tuitk_Init`を呼びます([example/hello.c](example/hello.c))。
既存のコードは、`include/tuitk_compat`をインクルードパスの先頭に置き、libtkの代わりに
tuitk(Linuxではlibmも)をリンクすれば、ソースを変えずにビルドできます。

### Pythonからの利用

既存のtkinterのプログラムを、端末で動かせます。標準の`tkinter`(Linuxでは`sudo apt install python3-tk`)が必要です。

```sh
make wheel                                 # dist/ にwheelができる
pip install --find-links dist tuitkinter   # 使うPythonのpipで。環境に合うものが選ばれる
python3 -m tuitkinter app.py               # app.pyは変更不要
```

wheelはPythonの版によらず、環境ごとに1つです。Windowsでは、MSYS2で`make wheel`を実行すると、python.org版のPython用と
MSYS2版のPython用の2つができます。Linux版は、glibc 2.17以降で動くようにしてあります。
`make sdist`では、ビルドに要るソースだけをまとめたもの(sdist)ができます。wheelが合わない環境では、pipがこれから
ビルドします(Cコンパイラ、make、Tclの開発用ファイルが要ります)。

プログラムの側で切り替えるときは、`import`を置き換えます。

```python
import tuitkinter as tk          # import tkinter as tk の代わり
from tuitkinter import ttk, messagebox
```

置き換えたファイルだけが端末版になります。ほかのファイルの`import tkinter`はウィンドウ版のままで、同時に使えます。
`python3 -m tuitkinter`で実行すると、使っているライブラリの分も含めて、すべて端末に表示されます。画面を使っている間の`print`は、終了後に表示されます。

大きさをピクセルで指定しているプログラム(`width=300`の`Frame`など)は、そのままでは1ピクセルが1文字になり、画面に収まりません。
1文字を何ピクセルとみなすかを指定すると、元に近い配置になります。

```sh
python3 -m tuitkinter --pixels 8x16 example/customers.py
```

プログラムの中では、`Tk()`より前に`tk.pixelcell(8, 16)`を呼びます。

Tcl/Tk 8.6を使うPythonが対象です。

### Pillowの画像

PillowのImageTkには対応していません。`python3 -m tuitkinter`では説明付きのエラーになりますが、
`import`を置き換えた場合、Windowsでは`master`に端末版の窓を渡すとPythonが強制終了します。
JPEGなどを表示するときは、PNGに変換して標準の`PhotoImage`に渡します。

```python
buf = io.BytesIO()
im.save(buf, "PNG")                        # im: Image.open(...)で開いた画像
photo = tk.PhotoImage(data=buf.getvalue())
```

## デザイナー(開発中)

画面を、実際に端末に出る姿のまま編集するアプリです。画面定義(`*.tkui.json`)は、VS Codeの拡張
tk-designerと同じ形式です。

```sh
make python
PYTHONPATH=build/python python3 -m tuitkinter --pixels 8x16 designer example/signup.tkui.json
```

| 操作 | 方法 |
|---|---|
| 選ぶ | 左の「構成」か、中央の画面でクリック。Escで親を選ぶ |
| 属性を変える | 右の一覧でEnterを押して入力し、もう一度Enter。空にすると既定値に戻る。画面でダブルクリックすると、文字の入力に移る |
| 足す | 左の「部品」から画面へドラッグ。Enterかダブルクリック、「追加」メニューなら、選んでいる所に足す |
| 動かす | 画面でドラッグ。Alt+矢印なら1つずつ動く(`grid`では隣の部品と入れ替わる) |
| 消す、戻す | Delete、Ctrl+Z(元に戻す)、Ctrl+Y(やり直す) |
| イベント | 右の「イベント」で、`command`や`bind`から呼ぶ処理の名前を決める。「+ bind」でイベントを足す |
| 変数 | 「追加」メニューの「変数」か、`textvariable`などの「(新しい変数)」で作る。左の「変数」で選ぶと、名前・型・初期値を変えられる |
| コードを生成 | Ctrl+G |
| 処理のコードへ移動 | イベントの行でF4。生成してから、処理の場所を知らせる(Vimからなら、そこを開く)。名前が空なら付ける |
| 子の並べ方 | 入れ物を選び、右の「子の並べ方」で`grid` `pack` `place`と、行・列の伸び方(`weight`)を変える |

`grid`では、空いているマスに落とすとそこへ、部品のあるマスに落とすと行を挿入して入ります。
横幅110桁以上の端末が目安です。

コードの生成(Python、C++、Zig、Tcl)には、tk-designerのコマンド`tkd`とNode.js 24以上が必要です。`tkd`に`PATH`が
通っていなければ、環境変数`TKD`に`tkd`か`packages/cli/dist/cli.js`の場所を設定してください。画面の属するプロジェクト
(`*.tkproj.json`)が無ければ、言語を尋ねて画面と同じフォルダに作ります。

### Vimから使う

`designer/vim`を`runtimepath`に加えると、`:TkDesign`で、今のバッファの画面定義をデザイナーで開けます(Vim 8.2以上の
`+terminal`か、Neovim)。新しいタブの端末で開き、終わると、保存していない変更の無いバッファを読み直します。
デザイナーでF4を押すと、デザイナーを閉じて、生成したコードの処理の場所を開きます。

```vim
set runtimepath+=~/tuitk/designer/vim
let g:tkdesign_env = {'PYTHONPATH': expand('~/tuitk/build/python')}   " wheelを入れていれば不要
```

| 設定 | 内容 |
|---|---|
| `g:tkdesign_python` | Pythonのコマンド(既定は`python3`、Windowsでは`python`) |
| `g:tkdesign_language` | 処理を開く言語(`python` `cpp` `zig` `tcl`)。省くと、いくつも生成しているときに尋ねる |
| `g:tkdesign_env` | デザイナーに渡す環境変数(`TKD`など) |

## 構成

| 場所 | 内容 |
|---|---|
| `src/*.c` | コア(ウィンドウ木、配置、イベント、描画) |
| `src/widgets/` | ウィジェット |
| `src/backend/` | 描画と入力。Linuxは端末の制御シーケンス、WindowsはコンソールAPI、ブラウザはWebSocket |
| `src/platform/` | OS依存処理。ビルド時にどちらか一方を選ぶ |
| `library/tuitk.tcl` | 標準バインディングとダイアログ。編集後は`tools/embed.sh`を実行 |
| `library/web.html` | ブラウザで表示するときのページ。編集後は`tools/embed_web.sh`を実行 |
| `python/` | Pythonとの連携(`tuitkinter`)。テストは`make python-test` |
| `designer/` | 画面のデザイナー(開発中) |
| `test/` | 自動テスト、本物のTkとの比較(`test/compare`)、保存した画面(`test/snapshots`) |

## ライセンス

[MIT](LICENSE)。`src/tuitk_grid.c`、`src/widgets/panedwindow.c`、`src/widgets/canvas.c`、`canvitem.c`、`canvgeom.c`の一部はTkの実装に基づきます([Tkのライセンス](thirdparty/LICENSE-tk.txt))。
