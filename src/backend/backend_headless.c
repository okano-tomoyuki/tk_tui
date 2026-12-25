/*
 * backend_headless.c -- 端末を使わないバックエンド(自動テスト用)
 *
 * 画面サイズはTuiHeadless_SetSize(tuitk::inject resize 幅 高さ)、それが無ければ
 * 環境変数TUITK_SIZE(例: "80x24")で決まる。描画結果はコアの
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

static int fixedW, fixedH;

static void Stop(void)
{
    fixedW = fixedH = 0;   /* 指定した大きさは、画面を閉じるまで有効 */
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

void TuiHeadless_SetSize(int w, int h)
{
    fixedW = w;
    fixedH = h;
}

static void Size(int *w, int *h)
{
    const char *s;
    if (fixedW > 0 && fixedH > 0) {
        *w = fixedW;
        *h = fixedH;
        return;
    }
    s = getenv("TUITK_SIZE");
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

/* 画素の画像は、TUITK_GRAPHICS=sixelのときだけ描く(テスト用)。送ったものはtuitk::graphics sentで見る */
static int Graphics(int *cw, int *ch)
{
    (void)cw;
    (void)ch;
    return 0;
}

static void Image(int x, int y, const char *data, size_t n)
{
    (void)x;
    (void)y;
    (void)data;
    (void)n;
}

const TuiBackend tuiHeadlessBackend = {"headless", 0,    Start, Stop, Size, Put,  Flush,    Poll,
                                       Beep,       NULL, NULL,  NULL, NULL, NULL, Graphics, Image};
