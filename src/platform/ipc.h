/*
 * ipc.h -- 同じマシンの、同じユーザーだけがつなげる待ち受けと接続(tuitk::attachが使う)
 *
 *   Linux    抽象名前空間のUnixドメインソケット "tuitk-<uid>-<名前>"(ファイルを作らない)
 *   macOS    $TMPDIR/tuitk-<uid>/<名前> のUnixドメインソケット(ディレクトリは0700)
 *   Windows  名前付きパイプ \\.\pipe\tuitk-<ユーザー名>-<名前>(本人だけのDACL、ネットワークからは断る)
 *
 * どの方式でも、相手のプロセスが同じユーザーかをOSに確かめる。サーバーはつないできた相手を、クライアントは
 * 待ち受けている相手を確かめる(先に同じ名前で待ち受けられて、パスワードを盗られないように)。
 * サーバーはTclのイベントループの中で動き、クライアントの関数は終わるまで待つ。
 */
#ifndef TUITK_IPC_H
#define TUITK_IPC_H

#include <stddef.h>

typedef struct TuiIpcServer TuiIpcServer;
typedef struct TuiIpcConn TuiIpcConn;

typedef struct TuiIpcHandlers {
    void (*accepted)(void *cd, TuiIpcConn *c);                          /* 同じユーザーと確かめた後 */
    void (*received)(void *cd, TuiIpcConn *c, const char *data, size_t n);
    void (*closed)(void *cd, TuiIpcConn *c);                            /* 相手が切った。cはこの後使えない */
} TuiIpcHandlers;

/* 名前に使える文字(英数字と . _ -、1〜40文字)か */
int TuiIpc_ValidName(const char *name);

/* 待ち受けを始める。失敗したらNULLを返し、errに理由を書く。同時につなげるのは1つだけ */
TuiIpcServer *TuiIpc_Listen(const char *name, const TuiIpcHandlers *h, void *cd, char *err, size_t errlen);
/* 待ち受けをやめる。つないでいる相手も切る(closedは呼ばない) */
void TuiIpc_Stop(TuiIpcServer *s);

/* 全部送るまで待つ。成功で1 */
int TuiIpc_Send(TuiIpcConn *c, const char *data, size_t n);
/* こちらから切る。サーバー側ではclosedを呼ばない */
void TuiIpc_Close(TuiIpcConn *c);

/* クライアント: つなぐ。失敗したらNULLとerr */
TuiIpcConn *TuiIpc_Connect(const char *name, char *err, size_t errlen);
/* クライアント: 届くまで待って読む。読んだバイト数、閉じられたら0、失敗なら-1 */
int TuiIpc_Recv(TuiIpcConn *c, char *buf, size_t n);

/* このユーザーが待ち受けている名前を、1つずつfnに渡す */
void TuiIpc_List(void (*fn)(void *cd, const char *name), void *cd);

/* 端末から、表示せずに1行読む(パスワード)。mallocした文字列か、読めなければNULL */
char *TuiIpc_ReadSecret(const char *prompt);

#endif
