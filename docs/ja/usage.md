# 使い方

[English](../usage.md) | 日本語

- [スクリプトの実行](#スクリプトの実行)
- [端末](#端末)
- [キーとマウス](#キーとマウス)
- [窓とタスクバー](#窓とタスクバー)
- [ブラウザで表示する(試作)](#ブラウザで表示する試作)
- [画像](#画像)
- [ピクセルで書かれたスクリプト](#ピクセルで書かれたスクリプト)
- [canvas](#canvas)
- [Cからの利用](#cからの利用)
- [環境変数](#環境変数)

Python(tkinter)からの使い方は、[Pythonからの利用](python.md)を見てください。

## スクリプトの実行

スクリプトは、`wish`の代わりに`tuish`で実行します。スクリプトはUTF-8で書いてください。

```sh
build/make/tuish example/widgets.tcl     # ウィジェット一覧
build/make/tuish example/explorer.tcl .  # ファイルの閲覧(タブとツリー)
build/make/tuish example/image.tcl a.png # 画像の表示
build/make/tuish example/canvas.tcl      # 時計と、ドラッグで動かせる図形
build/make/tuish example/windows.tcl     # 窓の移動・最大化・最小化とタスクバー
build/make/tuish example/style.tcl       # ttk::styleで暗い配色にした例
```

画面を使っている間に標準出力や標準エラー出力へ書いたもの(`puts`、`printf`、子プロセスの出力など)は、
画面を閉じてから表示されます。出力を見ながらデバッグしたいときは、`TUITK_OUTPUT=pass`で直接書けます(画面は乱れます)。

## コンソール

スクリプトを渡さずに`tuish`を起動すると、`wish`と同じく、空の窓とコンソールが開きます。Tclのコマンドを打つと、
その場で窓が変わります。上下のキーで前に打ったコマンドを呼び出せます。コンソールを閉じるか`exit`で終わります。

```sh
build/make/tuish                          # 空の窓とコンソール
build/make/tuish --console app.tcl        # 動いているスクリプトで、F12でコンソールを開け閉めする
```

`--console`を付けると、動いているスクリプトの中でF12でコンソールが開き、動かしたまま調べたり変えたりできます。
コマンドはグローバルの名前空間で、スクリプト自身のイベントの合間に実行します。標準出力と標準エラー出力への
`puts`はコンソールに出ます。端末は画面の操作に使っているので、標準入力を読む(`gets stdin`)とエラーになります。
スクリプトからは、Tkの`console`コマンド(`console show`、`console hide`、`console title`、`console eval`)も使えます。

![動いているスクリプトで、F12でコンソールを開く](../images/console.gif)

## 別の端末からつなぐ

`--allow-attach`を付けて起動したスクリプトには、同じマシンの別の端末からつないで、コンソールと同じようにコマンドを
実行できます。有効にしない限り、つなげません。

```sh
TUITK_ATTACH_PASSWORD=secret build/make/tuish --allow-attach=demo app.tcl   # 一方の端末で
build/make/tuish --attach demo                                              # 別の端末で。パスワードを尋ねる
echo 'set count' | TUITK_ATTACH_PASSWORD=secret build/make/tuish --attach demo
```

![動いているプログラムに、別の端末からつなぐ](../images/attach.gif)

端末から`--attach`を使うと、コマンドをつないだ先で実行するコンソールが開きます。標準入力がパイプやファイルなら、
1行ずつ(続きが要るコマンドはまとまるまで)順に実行して結果を書き、失敗したコマンドがあれば終了コード1で終わります。
`--attach`で名前を省くと、つなげるプログラムが1つならそれにつなぎ、いくつもあれば一覧を出します。`--allow-attach`で
名前を省くと、アプリの名前とプロセスID(`app.tcl-12345`)を使います。`TUITK_ATTACH=on`や`TUITK_ATTACH=名前`でも、
`--allow-attach`と同じになります。

つないでいる間は、画面の右下に`attached`と出ます。同時につなげるのは1つだけです。コマンドはコンソールと同じく
プログラム自身のイベントの合間に実行します。つないだ側の`exit`、`quit`、`detach`は、切るだけでプログラムは動き
続けます(手続きの中や`catch`の中から呼んでも同じです)。`exit 3`なら、つないだ側が終了コード3で終わります。
コンソールを閉じても切れます。プログラム自身を終わらせるには`destroy .`を使います。

つなげるのは、同じマシンの同じユーザーだけです。Linuxでは、ファイルを作らない抽象名前空間のUnixドメインソケットで
待ち受けます。macOSでは、本人だけが読めるディレクトリのUnixドメインソケットで待ち受けます。Windowsでは、本人だけが
開けて、ほかのマシンからはつなげない名前付きパイプで待ち受けます。どちらの側も、相手が同じユーザーかを確かめます。
そのうえでパスワードが要ります。パスワードはコマンドラインでは渡しません。決め方は`TUITK_ATTACH_AUTH`で選びます。

| `TUITK_ATTACH_AUTH` | パスワード |
|---|---|
| (指定しない) | `TUITK_ATTACH_PASSWORD`、またはファイル`TUITK_ATTACH_PASSWORD_FILE`の1行目 |
| `generate` | 新しく作ったもの。つながるまで(長くて2分)プログラムの画面の右下に出す |
| `none` | パスワードなし。自分のプロセスなら、どれでもつなげる |

つなぐ側は、パスワードを`TUITK_ATTACH_PASSWORD`か`TUITK_ATTACH_PASSWORD_FILE`から読むか、端末で尋ねます。
パスワードが違うと、1秒待ってから答えます。5回続けて違うと、1分の間はどのクライアントも断ります。

## 端末

**Linux。** xterm互換の端末(たいていの端末、tmux、Windows Terminalなど)で動きます。色数は自動で判別します。
違う場合は`TUITK_COLORS`を指定してください。罫線や「○」などの曖昧な幅の文字を2桁で表示する端末の設定にも、
画面を開くときに問い合わせて合わせます(枠などはASCIIの文字で描きます)。うまくいかないときは、`TUITK_AMBIGUOUS`に
`1`か`2`を指定してください。

**Windows。** コマンドプロンプト、Windows Terminal、MSYS2の端末(mintty)から実行できます。Git Bashは既定でコンソールを
使わずにプログラムを動かすので、`winpty build/make/tuish.exe app.tcl`のようにwinptyを通すか、`MSYS=enable_pcon`を
指定してください。`TUITK_CONSOLE=new`を指定すると、コンソールでない端末から起動したときに、別のコンソールの窓を開いて
そこに表示します。`tcl86.dll`が見つからないと言われたら、MSYS2の`mingw64/bin`をPATHに加えてください。

**macOS。** ターミナル.appやiTerm2などのxterm互換の端末で、Linuxと同じように動きます。Altを使うショートカット
(メニューバーを開くAlt+Fなど)には、OptionキーをMetaとして働かせてください。ターミナル.appでは「Optionをメタキーとして
使用」、iTerm2ではOptionキーを「Esc+」にします。

**クリップボード。** コピーしたもの(`clipboard`)は、OSのクリップボードにも入ります。Linuxなどでは端末を通して書くので
(OSC 52)、対応する端末でだけ有効です。tmuxの中では`set -g set-clipboard on`が要ります。端末の貼り付け操作
(Ctrl+Shift+Vなど)は、改行を含めて1回の貼り付けとして入ります。

**題名とフォーカス。** 手前の窓の題名(`wm title`)を、端末のタブ、コンソールの窓、ブラウザのタブの題名にします。
終わるときには、対応する端末(xterm、tmuxなど)で元の題名に戻します。`TUITK_TITLE=off`なら題名を変えません。
フォーカスを知らせる端末(今の端末の多く。tmuxでは`set -g focus-events on`が要る)とブラウザでは、ほかの窓に切り替えると、
Tkと同じく、フォーカスのあるウィジェットに`<FocusOut>`が届き、`focus`は空を返します。戻ると同じウィジェットに`<FocusIn>`が届きます。

端末へ画面を送るのは、毎秒60回までです(`TUITK_MAX_FPS`)。

## キーとマウス

| キー | 動作 |
|---|---|
| Tab、Shift+Tab | 移動。`text`の中ではTabが文字として入るため、Ctrl+Tabで移動する |
| Space、Enter | ボタンなどの実行 |
| F10 | メニュー |
| Ctrl+C、Alt+F4 | 手前の窓を閉じる。文字列を選択しているときのCtrl+Cはコピー。アプリケーションがCtrl+Cを`bind`しているときは閉じない |
| Ctrl+Insert、Shift+Delete、Shift+Insert | コピー、切り取り、貼り付け |
| Ctrl+Y | やり直し(`<<Redo>>`)。キーを区別できる端末では、Tkと同じCtrl+Shift+Zも使える |
| Ctrl+PageUp、Ctrl+PageDown | タブの切り替え(`ttk::notebook::enableTraversal`を呼んだとき) |
| F6、Shift+F6 | 窓を順に移る |
| 矢印、Home、End | `scale`の値を変える。`spinbox`は上下キーで変える |

`<<Copy>>` `<<Paste>>` `<<SelectAll>>` `<<Undo>>`などの標準の仮想イベントにも対応し、`event add`で割り当てを
変えられます。マウスも使えます。`panedwindow`の境界を動かせるのはマウスだけです。

`<KeyRelease>`は、Windowsのコンソール、ブラウザ、Kittyのキーボード方式に対応する端末(kitty、WezTerm、foot、
Ghosttyなど)で届きます。ほかの端末はキーを押したことしか知らせないため、`<KeyRelease>`への`bind`は動きません。

## 窓とタスクバー

![窓とタスクバー](../images/windows.gif)

窓(最初の窓`.`と`toplevel`)は、題名の行のドラッグで動き、右端・下端・右下の角の枠のドラッグで大きさが変わります
(`wm resizable`で禁止できます)。題名の行の右端の`[_]`で最小化、`[^]`で最大化(`[v]`で元に戻す)、`[x]`で閉じます。
題名の行のダブルクリックでも最大化します。

最小化した窓があるときや、窓が2つ以上あるときは、端末の最下行にタスクバーが出ます。クリックで窓を切り替え、
F6とShift+F6でも順に移れます。`tuitk::taskbar on|off|auto`と`TUITK_TASKBAR`で、出し方を変えられます。

最初の窓を端末いっぱいに出したいときは、`TUITK_ROOT`に`zoomed`(枠あり)か`fullscreen`(枠なし)を指定してください。

## ブラウザで表示する(試作)

`TUITK_BACKEND=web`を指定すると、端末の代わりにブラウザに表示します。起動すると、開くURLを標準エラー出力に書きます。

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

## 画像

画像は8x16ピクセルを1文字分に縮め、1文字につき上下2色で表示します。`image width`や`get`などの値はピクセルのままです。
比率は変えられます。また、小さなアイコンは色の印にしか見えないため、代わりに表示する文字を指定できます。

```tcl
tuitk::imagecell 1 2              ;# 1ピクセルを半文字分にする(既定は 8 16)
image create photo save -file save.png
tuitk::imagetext save "保存"      ;# 画像の代わりにこの文字を表示する
button .b -image save
```

形式は、`image create photo`がPNG、GIF、PPM/PGM、`image create bitmap`がXBMです。

### sixelに対応する端末では細かく描く

sixelで画素を描ける端末(Windows Terminal 1.22以降、`terminal.integrated.enableImages`を有効にしたVS Codeの端末、
xterm、foot、WezTerm、mlterm、Konsoleなど)では、photoの画像を1文字2色ではなく、画像の画素のまま描きます。占める
セルは今までと同じなので、配置は変わりません。画像は、画面を開くときに端末に尋ねた1セルのピクセル数に合わせて
広げたり縮めたりします。

窓やメニューが画像の一部を隠すときは、見えている長方形の範囲だけを画素で描きます。見えている部分が長方形に
ならなければ、その画像はセルで描きます。bitmapの画像、`tuitk::imagetext`を指定した画像、画面の最後の行にかかる
部分も、セルで描きます。

画素で描いているかと、描いていないときの理由は`tuitk::graphics`で分かります。

```tcl
tuitk::graphics    ;# protocol sixel cell {10 20} reason {}
```

`TUITK_GRAPHICS=off`でいつもセルで描き、`TUITK_GRAPHICS=sixel`で、対応を知らせない端末でもsixelを使います。
端末が1セルのピクセル数を知らせないときは、`TUITK_CELL_PIXELS`(例: `10x20`)で指定します。

Windowsのmintty(MSYS2やGit Bashの端末)では、プログラムの出力はConPTYかwinptyを通って届き、sixelは途中で
落とされるので、画像はセルで描きます。Windows Terminalやコマンドプロンプトでは画素で描きます。

## ピクセルで書かれたスクリプト

大きさや位置の数値は、既定では文字数です(`-width 30`の`frame`は30桁)。ウィンドウ用にピクセルで書かれたスクリプトを
動かすときは、ウィジェットを作る前に換算の割合を指定します。

```tcl
tuitk::pixelcell 8 16                          ;# 8x16ピクセルを1文字分にする(既定は 1 1)
frame .f -width 200 -height 100                ;# 25桁x6行になる
```

`winfo width`やイベントの`%x`などもピクセルになります。`canvas`と画像の縮尺も同じ値に変わります。
文字数で指定したい所には、`-padx 1u`のように`u`を付けます。

## canvas

![canvas](../images/canvas.gif)

`canvas`の中だけは、ピクセル単位の座標をそのまま使えます。8x16ピクセルを1文字分として、斜めの線や円は点字、
水平・垂直の線は罫線、塗りつぶしは半文字単位の色で描きます。点字を表示できるフォントが必要です。

```tcl
canvas .c -width 200 -height 200               ;# 25桁x13行になる
.c create oval 10 10 190 190
.c bind all <Button-1> {puts "%x %y"}          ;# 座標はcanvasの単位(文字の中心)
tuitk::canvascell 4 8                          ;# 4x8ピクセルを1文字分にする(既定は 8 16)
```

canvasの`winfo width`と`winfo height`もピクセル単位です。`winfo reqwidth`や`winfo x`、ほかのウィジェットの大きさは
文字単位のままです。`postscript`と`-stipple`には対応していません。

## Cからの利用

Cからは`Tk_Init`の代わりに`Tuitk_Init`を呼びます([example/hello.c](../../example/hello.c))。
既存のコードは、`include/tuitk_compat`をインクルードパスの先頭に置き、libtkの代わりにtuitk(Linuxではlibmも)を
リンクすれば、ソースを変えずにビルドできます。

## 環境変数

| 変数 | 値 | 意味 |
|---|---|---|
| `TUITK_COLORS` | `truecolor` `256` `16` `8` `0` | 端末の色数(自動で判別する) |
| `TUITK_AMBIGUOUS` | `1` `2` | 端末での曖昧な幅の文字の桁数(自動で問い合わせる) |
| `TUITK_ROOT` | `zoomed` `fullscreen` | 最初の窓を端末いっぱいに出す |
| `TUITK_TASKBAR` | `on` `off` `auto` | タスクバーの出し方 |
| `TUITK_TITLE` | `off` | 端末やコンソールの窓の題名を変えない |
| `TUITK_MAX_FPS` | 数 | 画面を送る毎秒の回数の上限(既定は60、`0`で上限なし) |
| `TUITK_OUTPUT` | `pass` | 画面を使っている間も、標準出力と標準エラー出力を直接書く |
| `TUITK_GRAPHICS` | `auto` `sixel` `off` | sixelに対応する端末で、photoの画像を画素で描く(既定は`auto`) |
| `TUITK_CELL_PIXELS` | `幅x高さ` | 端末が知らせないときの、1セルのピクセル数 |
| `TUITK_ATTACH` | `on`、名前 | 別の端末からつなげるようにする(`--allow-attach`と同じ) |
| `TUITK_ATTACH_AUTH` | `generate` `none` | つなぐときのパスワードの決め方([別の端末からつなぐ](#別の端末からつなぐ)) |
| `TUITK_ATTACH_PASSWORD` | 文字列 | つなぐときのパスワード(プログラムとつなぐ側の両方で使う) |
| `TUITK_ATTACH_PASSWORD_FILE` | パス | 1行目がつなぐときのパスワードのファイル |
| `TUITK_CONSOLE` | `new` | Windows: コンソールでない端末から起動したとき、別のコンソールの窓を開く |
| `TUITK_BACKEND` | `web` | ブラウザに表示する(試作) |
| `TUITK_WEB` | `host:port` | ブラウザ表示で待ち受ける場所(既定は`127.0.0.1:8080`) |
