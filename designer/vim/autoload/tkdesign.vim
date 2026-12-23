" tkdesign: デザイナーを:terminalで開き、終わったら変わったファイルを読み直す。
" デザイナーで処理のコードへ移動(F4)したときは、そのファイルの処理の場所を開く。

" designer/vim/autoload/tkdesign.vim から見た designer/
let s:designer = fnamemodify(resolve(expand('<sfile>:p')), ':h:h:h')

function! s:error(text) abort
  echohl ErrorMsg
  echomsg 'tkdesign: ' . a:text
  echohl None
endfunction

" デザイナーを起動するコマンド
function! tkdesign#command(file, jump) abort
  let python = get(g:, 'tkdesign_python', has('win32') ? 'python' : 'python3')
  let command = [python, '-m', 'tuitkinter', '--pixels', '8x16', s:designer, '--jump', a:jump]
  if !empty(get(g:, 'tkdesign_language', ''))
    let command += ['--language', g:tkdesign_language]
  endif
  return command + [a:file]
endfunction

function! tkdesign#open(file) abort
  let file = fnamemodify(empty(a:file) ? expand('%') : a:file, ':p')
  if file !~? '\.json$' || !filereadable(file)
    call s:error('画面定義(*.tkui.json)を指定してください: ' . file)
    return
  endif
  let buffer = bufnr('^' . fnameescape(file) . '$')
  if buffer > 0 && getbufvar(buffer, '&modified')
    call s:error('保存していない変更があります: ' . file)
    return
  endif
  let state = {'jump': tempname(), 'window': win_getid(), 'buffer': -1}
  let command = tkdesign#command(file, state.jump)
  let env = get(g:, 'tkdesign_env', {})
  tabnew
  try
    if has('nvim')
      let state.buffer = bufnr('%')
      call termopen(command, {'env': env, 'on_exit': {job, code, event -> tkdesign#finish(state)}})
      startinsert
    else
      let state.buffer = term_start(command, {'curwin': 1, 'env': env, 'term_name': 'tkdesign',
            \ 'exit_cb': {job, code -> timer_start(0, {timer -> tkdesign#finish(state)})}})
    endif
  catch
    let message = v:exception
    tabclose
    call win_gotoid(state.window)
    call s:error(message)
  endtry
endfunction

" デザイナーが終わったとき。端末を閉じ、変わったファイルを読み直し、処理の場所へ移る
function! tkdesign#finish(state) abort
  if a:state.buffer > 0 && bufexists(a:state.buffer)
    execute 'bwipeout!' a:state.buffer
  endif
  call win_gotoid(a:state.window)
  " 保存していない変更の無いバッファだけを、尋ねずに読み直す
  let autoread = &g:autoread
  set autoread
  try
    checktime
  finally
    let &g:autoread = autoread
  endtry
  if !filereadable(a:state.jump)
    return
  endif
  try
    let place = json_decode(join(readfile(a:state.jump), "\n"))
  finally
    call delete(a:state.jump)
  endtry
  " 開いているウィンドウがあればそこへ移り、無ければ開く(今のバッファを閉じられなければ分割する)
  execute 'drop' fnameescape(place.file)
  checktime
  call cursor(place.line, 1)
  normal! $zvzz
endfunction
