" tkdesign: 画面定義(*.tkui.json)を、端末の中のデザイナーで編集する。
" 使い方は、リポジトリのREADME.mdの「デザイナー」を参照。
if exists('g:loaded_tkdesign') || !(has('terminal') || has('nvim'))
  finish
endif
let g:loaded_tkdesign = 1

command! -nargs=? -complete=file TkDesign call tkdesign#open(<q-args>)
