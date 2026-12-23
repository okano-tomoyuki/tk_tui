# デザイナー(開発中)

[English](../designer.md) | 日本語

画面を、実際に端末に出る姿のまま編集するアプリです。画面定義(`*.tkui.json`)は、VS Codeの拡張tk-designerと同じ形式です。

```sh
make python
PYTHONPATH=build/python python3 -m tuitkinter --pixels 8x16 designer example/signup.tkui.json
```

`tuitkinter`のwheelを入れていれば、`PYTHONPATH`は要りません。横幅110桁以上の端末が目安です。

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

コードの生成(Python、C++、Zig、Tcl)には、tk-designerのコマンド`tkd`とNode.js 24以上が必要です。`tkd`に`PATH`が
通っていなければ、環境変数`TKD`に`tkd`か`packages/cli/dist/cli.js`の場所を設定してください。画面の属するプロジェクト
(`*.tkproj.json`)が無ければ、言語を尋ねて画面と同じフォルダに作ります。

## Vimから使う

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
