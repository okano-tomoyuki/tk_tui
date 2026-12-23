/*
 * backend_headless.c -- 端末を使わないバックエンド(自動テスト用)
 *
 * 画面サイズは環境変数TUITK_SIZE(例: "80x24")で決まる。描画結果はコアの
 * セルバッファに残るので、tuitk::screen等で確認できる。
 */
#include <stdio.h>
#include <stdlib.h>
#include "backend.h"

static int Start(char *err, size_t errlen)
{
    (void)err;
    (void)errlen;
    return 0;
}

static void Stop(void)
{
}

static void Beep(void)
{
}

static int Poll(TuiInput *in)
{
    (void)in;
    return 0;
}

static void Flush(int x, int y)
{
    (void)x;
    (void)y;
}

static void Size(int *w, int *h)
{
    const char *s = getenv("TUITK_SIZE");
    if (!s || sscanf(s, "%dx%d", w, h) != 2 || *w < 1 || *h < 1) {
        *w = 80;
        *h = 24;
    }
}

static void Put(int x, int y, const TuiCell *cells, int n)
{
    (void)x;
    (void)y;
    (void)cells;
    (void)n;
}

const TuiBackend tuiHeadlessBackend = {"headless", 0,    Start, Stop, Size, Put, Flush,
                                       Poll,       Beep, NULL,  NULL, NULL, NULL};
