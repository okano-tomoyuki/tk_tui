/*
 * vtin.h -- 端末から届いたバイト列を、キーとマウスの入力に直す
 *
 * OSにも端末にも触れない。1バイトずつ渡し、できた入力を取り出す。
 */
#ifndef TUITK_VTIN_H
#define TUITK_VTIN_H

#include "backend.h"

void TuiVtIn_Reset(void);
void TuiVtIn_Feed(unsigned char b);
/* 続きを待っている途中なら真。Escキーと、Escで始まる並びは、続きが来るかどうかでしか区別できない。 */
int  TuiVtIn_Waiting(void);
/* 続きが来なかった。届いた分だけで確定する。 */
void TuiVtIn_Timeout(void);
int  TuiVtIn_Next(TuiInput *in);

#endif
