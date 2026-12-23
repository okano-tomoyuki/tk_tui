#!/bin/sh
# library/web.html を src/tuitk_web_page.c に変換する(ブラウザ用のバックエンドが返すページ)。
# 生成物をリポジトリに含めているので、通常のビルドではこのスクリプトは不要。
cd "$(dirname "$0")/.." || exit 1
{
    echo '/* tools/embed_web.sh が library/web.html から生成したファイル。直接編集しないこと。 */'
    echo '#include <stddef.h>'
    echo
    echo 'const char *const tuiWebPage[] = {'
    sed -e 's/\\/\\\\/g' -e 's/"/\\"/g' -e 's/^/    "/' -e 's/$/",/' library/web.html
    echo '    NULL'
    echo '};'
} > "${1:-src/tuitk_web_page.c}"
