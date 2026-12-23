#!/bin/sh
# library/tuitk.tcl を src/tuitk_library.c に変換する。
# 生成物をリポジトリに含めているので、通常のビルドではこのスクリプトは不要。
cd "$(dirname "$0")/.." || exit 1
{
    echo '/* tools/embed.sh が library/tuitk.tcl から生成したファイル。直接編集しないこと。 */'
    echo '#include "tuitk_int.h"'
    echo
    echo 'const char *const tuiLibraryScript[] = {'
    sed -e 's/\\/\\\\/g' -e 's/"/\\"/g' -e 's/^/    "/' -e 's/$/",/' library/tuitk.tcl
    echo '    NULL'
    echo '};'
} > "${1:-src/tuitk_library.c}"
