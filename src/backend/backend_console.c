/*
 * backend_console.c -- Windowsコンソールを直接使うバックエンド
 *
 * MSYS2のncursesは全角文字を1セルとして書き込み、入力した日本語も文字として
 * 返さないため、Windowsではcursesを使わない。
 * 出力はVTエスケープシーケンス、入力はReadConsoleInputWで行う。Windows 10以降が対象。
 *
 * 画面は、専用のスクリーンバッファを作って描く。アプリケーションや子プロセスが
 * 標準出力に書いたものは元のバッファに残り、画面を閉じると見える。
 */
#if !defined(_WIN32_WINNT) || _WIN32_WINNT < 0x0600
#  undef _WIN32_WINNT
#  define _WIN32_WINNT 0x0600    /* GetFileInformationByHandleEx */
#endif
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include "backend.h"
#include "vtout.h"
#include "../platform/platform.h"

#ifndef ENABLE_VIRTUAL_TERMINAL_PROCESSING
#  define ENABLE_VIRTUAL_TERMINAL_PROCESSING 0x0004
#endif
#ifndef ENABLE_VIRTUAL_TERMINAL_INPUT
#  define ENABLE_VIRTUAL_TERMINAL_INPUT 0x0200
#endif

static HANDLE hIn, hOut, hMain;  /* hOutは描くバッファ、hMainは元の標準出力 */
static int ownBuffer;            /* hOutを自分で作ったか。作れなければ、元のバッファの代替画面に描く */
static int newConsole;           /* 標準入出力がコンソールでないので、別の窓を開いた(TUITK_CONSOLE=new) */
static DWORD oldIn, oldOut;
static int scrW, scrH;
static DWORD buttons;            /* 直前のマウスボタンの状態 */
static wchar_t highSurrogate;
static TuiInput queue[16];
static int qHead, qCount;

/* ---------------------------------------------------------------- 出力 */

/* vtoutが作ったUTF-8の文字列を、UTF-16に直して書く。 */
static void Send(void)
{
    wchar_t w[2048];
    size_t n, i = 0;
    const char *s = TuiVtOut_Take(&n);
    while (i < n) {
        size_t k = n - i > 2048 ? 2048 : n - i;
        DWORD done, want;
        wchar_t *p = w;
        if (i + k < n) {
            while (k > 1 && ((unsigned char)s[i + k] & 0xC0) == 0x80) {
                k--;   /* 文字の途中で切らない */
            }
        }
        want = (DWORD)MultiByteToWideChar(CP_UTF8, 0, s + i, (int)k, w, 2048);
        while (want && WriteConsoleW(hOut, p, want, &done, NULL) && done) {
            p += done;
            want -= done;
        }
        i += k;
    }
}

static void Flush(int cx, int cy)
{
    TuiVtOut_Flush(cx, cy);
    Send();
}

static void Beep_(void)
{
    TuiVtOut_Add("\a");
    Send();
}

/* ---------------------------------------------------------- 起動・終了 */

/* 窓に見えている桁数と行数 */
static int WindowSize(HANDLE h, int *w, int *ht)
{
    CONSOLE_SCREEN_BUFFER_INFO info;
    if (!GetConsoleScreenBufferInfo(h, &info)) {
        return 0;
    }
    *w = info.srWindow.Right - info.srWindow.Left + 1;
    *ht = info.srWindow.Bottom - info.srWindow.Top + 1;
    return *w > 0 && *ht > 0;
}

/* 自分のバッファの大きさを窓に合わせる(スクロールバーが出ないように) */
static void FitBuffer(int w, int h)
{
    COORD size;
    if (!ownBuffer) {
        return;
    }
    size.X = (SHORT)w;
    size.Y = (SHORT)h;
    SetConsoleScreenBufferSize(hOut, size);
}

static void OpenBuffer(void)
{
    const char *mode = getenv("TUITK_OUTPUT");
    HANDLE b;
    int w, h;
    ownBuffer = 0;
    if (mode && strcmp(mode, "pass") == 0) {
        return;
    }
    b = CreateConsoleScreenBuffer(GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                                  CONSOLE_TEXTMODE_BUFFER, NULL);
    if (b == INVALID_HANDLE_VALUE) {
        return;
    }
    if (!SetConsoleActiveScreenBuffer(b)) {
        CloseHandle(b);
        return;
    }
    hOut = b;
    ownBuffer = 1;
    if (WindowSize(hMain, &w, &h)) {
        FitBuffer(w, h);
    }
}

/*
 * 描いている間に窓の大きさが変わっても、元のバッファは古い大きさのままなので、戻す前に合わせる。
 * 合わせないと、窓より大きい元のバッファが正しく表示されない(Windows Terminalなど、ConPTYの上で)。
 */
static void FitMain(void)
{
    CONSOLE_SCREEN_BUFFER_INFO info;
    SMALL_RECT r;
    COORD size;
    int w, h, top;
    if (!WindowSize(hOut, &w, &h) || !GetConsoleScreenBufferInfo(hMain, &info)) {
        return;
    }
    size = info.dwSize;
    if (size.X < w) {
        size.X = (SHORT)w;
    }
    if (size.Y < h) {
        size.Y = (SHORT)h;
    }
    if (size.X != info.dwSize.X || size.Y != info.dwSize.Y) {
        SetConsoleScreenBufferSize(hMain, size);
    }
    top = info.dwCursorPosition.Y - h + 1;      /* カーソルが見える位置。できるだけ元の上端のまま */
    if (top < info.srWindow.Top) {
        top = info.srWindow.Top;
    }
    if (top > size.Y - h) {
        top = size.Y - h;
    }
    if (top < 0) {
        top = 0;
    }
    r.Left = 0;
    r.Top = (SHORT)top;
    r.Right = (SHORT)(w - 1);
    r.Bottom = (SHORT)(top + h - 1);
    SetConsoleWindowInfo(hMain, TRUE, &r);
}

static void CloseBuffer(void)
{
    if (!ownBuffer) {
        return;
    }
    FitMain();
    SetConsoleActiveScreenBuffer(hMain);
    CloseHandle(hOut);
    hOut = hMain;
    ownBuffer = 0;
}

/* MSYS2やGit Bashの端末(mintty)の、疑似コンソールを使わない接続か。パイプの名前が"msys-…-pty…"になる */
static int MsysPty(HANDLE h)
{
    union {
        FILE_NAME_INFO info;
        char buf[sizeof(FILE_NAME_INFO) + 512 * sizeof(WCHAR)];
    } u;

    WCHAR name[513];
    DWORD n;
    if (GetFileType(h) != FILE_TYPE_PIPE) {
        return 0;
    }
    if (!GetFileInformationByHandleEx(h, FileNameInfo, &u, sizeof u)) {
        return 0;
    }
    n = u.info.FileNameLength / sizeof(WCHAR);
    if (n > 512) {
        n = 512;
    }
    memcpy(name, u.info.FileName, n * sizeof(WCHAR));
    name[n] = 0;
    return wcsstr(name, L"-pty") && (wcsstr(name, L"msys-") || wcsstr(name, L"cygwin-"));
}

/*
 * 別のコンソールの窓を開いて、そこに描く(tvisionと同じ方式)。標準入出力は元のまま残すので、
 * アプリケーションが書いたものは元の端末に出る。
 */
static int OpenNewConsole(void)
{
    HANDLE std[3];
    DWORD ids[3] = {STD_INPUT_HANDLE, STD_OUTPUT_HANDLE, STD_ERROR_HANDLE};
    int i;
    for (i = 0; i < 3; i++) {
        std[i] = GetStdHandle(ids[i]);
    }
    FreeConsole();                                  /* 見えないコンソールにつながっていることがある */
    if (!AllocConsole()) {
        return 0;
    }
    for (i = 0; i < 3; i++) {
        SetStdHandle(ids[i], std[i]);   /* AllocConsoleが書き換えた分を戻す */
    }
    hIn = CreateFileW(L"CONIN$", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING,
                      0, NULL);
    hMain = CreateFileW(L"CONOUT$", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                        OPEN_EXISTING, 0, NULL);
    if (hIn == INVALID_HANDLE_VALUE || hMain == INVALID_HANDLE_VALUE) {
        if (hIn != INVALID_HANDLE_VALUE) {
            CloseHandle(hIn);
        }
        if (hMain != INVALID_HANDLE_VALUE) {
            CloseHandle(hMain);
        }
        FreeConsole();
        return 0;
    }
    SetConsoleTitleW(L"tuitk");
    newConsole = 1;
    return 1;
}

static void CloseNewConsole(void)
{
    if (!newConsole) {
        return;
    }
    CloseHandle(hIn);
    CloseHandle(hMain);
    FreeConsole();
    newConsole = 0;
}

static int Start(char *err, size_t errlen)
{
    const char *mode = getenv("TUITK_CONSOLE");
    hIn = GetStdHandle(STD_INPUT_HANDLE);
    hMain = GetStdHandle(STD_OUTPUT_HANDLE);
    if (!GetConsoleMode(hIn, &oldIn) || !GetConsoleMode(hMain, &oldOut)) {
        if (mode && strcmp(mode, "new") == 0) {
            if (!OpenNewConsole()) {
                snprintf(err, errlen, "cannot open a new console window");
                return -1;
            }
            GetConsoleMode(hIn, &oldIn);
            GetConsoleMode(hMain, &oldOut);
        } else if (MsysPty(hIn) || MsysPty(hMain)) {
            snprintf(err, errlen,
                     "standard input/output is not a Windows console. This terminal (mintty of "
                     "Git Bash or MSYS2) runs programs without a pseudo console: start the program through "
                     "winpty, set MSYS=enable_pcon, or set TUITK_CONSOLE=new to open a separate console window");
            return -1;
        } else {
            snprintf(err, errlen,
                     "standard input/output is not a Windows console "
                     "(set TUITK_CONSOLE=new to open a separate console window)");
            return -1;
        }
    }
    hOut = hMain;
    OpenBuffer();
    if (!SetConsoleMode(hOut,
                        ENABLE_PROCESSED_OUTPUT | ENABLE_WRAP_AT_EOL_OUTPUT | ENABLE_VIRTUAL_TERMINAL_PROCESSING)) {
        CloseBuffer();
        CloseNewConsole();
        snprintf(err, errlen, "this console does not support escape sequences (Windows 10 or later is required)");
        return -1;
    }
    /* ENABLE_PROCESSED_INPUTを外してCtrl+Cをキーとして受け取り、簡易編集モードも切る。 */
    SetConsoleMode(hIn, ENABLE_EXTENDED_FLAGS | ENABLE_WINDOW_INPUT | ENABLE_MOUSE_INPUT);
    if (!WindowSize(hOut, &scrW, &scrH)) {
        scrW = 80;
        scrH = 25;
    }
    buttons = 0;
    highSurrogate = 0;
    qHead = qCount = 0;
    TuiVtOut_Init(VT_TRUECOLOR, 1);
    TuiVtOut_Add(ownBuffer ? "\033[2J" : "\033[?1049h\033[2J");
    Send();
    return 0;
}

/* ---------------------------------------------------------------- 題名 */

static wchar_t *savedTitle;          /* 始める前のコンソールの題名。変えていなければNULL */

static void SetTitle(const char *s)
{
    int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, NULL, 0);
    wchar_t *w;
    if (n <= 0 || (w = (wchar_t *)malloc(sizeof(wchar_t) * (size_t)n)) == NULL) {
        return;
    }
    MultiByteToWideChar(CP_UTF8, 0, s, -1, w, n);
    if (!savedTitle && (savedTitle = (wchar_t *)calloc(1024, sizeof(wchar_t))) != NULL) {
        GetConsoleTitleW(savedTitle, 1024);
    }
    SetConsoleTitleW(w);
    free(w);
}

static void RestoreTitle(void)
{
    if (savedTitle) {
        SetConsoleTitleW(savedTitle);
        free(savedTitle);
        savedTitle = NULL;
    }
}

static void Stop(void)
{
    RestoreTitle();
    TuiVtOut_Add(ownBuffer ? "\033[0m\033[?25h" : "\033[0m\033[?25h\033[?1049l");
    Send();
    CloseBuffer();
    SetConsoleMode(hOut, oldOut);
    SetConsoleMode(hIn, oldIn | ENABLE_EXTENDED_FLAGS);
    CloseNewConsole();
    TuiVtOut_Free();
}

static void Size(int *w, int *h)
{
    *w = scrW;
    *h = scrH;
}

/* ---------------------------------------------------------------- 入力 */

static TuiInput *Push(TuiInputType type, DWORD ctrl)
{
    TuiInput *in;
    const int cap = (int)(sizeof queue / sizeof queue[0]);
    if (qCount == cap) {
        return NULL;
    }
    in = &queue[(qHead + qCount++) % cap];
    memset(in, 0, sizeof *in);
    in->type = type;
    if (ctrl & SHIFT_PRESSED) {
        in->mods |= TUI_SHIFT;
    }
    if (ctrl & (LEFT_CTRL_PRESSED | RIGHT_CTRL_PRESSED)) {
        in->mods |= TUI_CONTROL;
    }
    if (ctrl & (LEFT_ALT_PRESSED | RIGHT_ALT_PRESSED)) {
        in->mods |= TUI_ALT;
    }
    return in;
}

static void DecodeKey(const KEY_EVENT_RECORD *k)
{
    static const struct {
        WORD vk;
        const char *sym;
    } map[] = {{VK_UP, "Up"},         {VK_DOWN, "Down"},     {VK_LEFT, "Left"},      {VK_RIGHT, "Right"},
               {VK_HOME, "Home"},     {VK_END, "End"},       {VK_PRIOR, "Prior"},    {VK_NEXT, "Next"},
               {VK_INSERT, "Insert"}, {VK_DELETE, "Delete"}, {VK_BACK, "BackSpace"}, {VK_TAB, "Tab"},
               {VK_RETURN, "Return"}, {VK_ESCAPE, "Escape"}};

    DWORD ctrl = k->dwControlKeyState;
    unsigned int ch = (unsigned short)k->uChar.UnicodeChar;
    char sym[16] = "";
    TuiInput *in;
    size_t i;
    int isCtrl = (ctrl & (LEFT_CTRL_PRESSED | RIGHT_CTRL_PRESSED)) != 0;
    /* Altを離したときに文字があれば、Alt+テンキーによる文字入力なので、押したものとして扱う。 */
    int up = !k->bKeyDown && !(k->wVirtualKeyCode == VK_MENU && ch);
    TuiInputType type = up ? TUI_IN_KEYUP : TUI_IN_KEY;

    /* IMEやペーストの文字は仮想キーが0で、押したイベントと対にならないので、離したことは送らない。 */
    if (up && !k->wVirtualKeyCode) {
        return;
    }
    /* IMEやペーストでは仮想キーが0になるため、文字があれば文字を優先する。 */
    if (k->wVirtualKeyCode && (k->bKeyDown || up)) {
        for (i = 0; i < sizeof map / sizeof map[0]; i++) {
            if (map[i].vk == k->wVirtualKeyCode) {
                strcpy(sym, map[i].sym);
            }
        }
        if (k->wVirtualKeyCode >= VK_F1 && k->wVirtualKeyCode <= VK_F24) {
            sprintf(sym, "F%d", k->wVirtualKeyCode - VK_F1 + 1);
        }
    } else if (ch == '\r' || ch == '\n') {
        strcpy(sym, "Return");
    } else if (ch == '\t') {
        strcpy(sym, "Tab");
    } else if (ch == 27) {
        strcpy(sym, "Escape");
    } else if (ch == 8 || ch == 127) {
        strcpy(sym, "BackSpace");
    }
    if (*sym) {
        if ((in = Push(type, ctrl)) != NULL) {
            strcpy(in->keysym, sym);
        }
        return;
    }
    /* ConPTYはNUL文字(端末でのCtrl+Space)を、US配列でのCtrl+@にあたるキーに変換して渡す。 */
    if (!ch && isCtrl && (ctrl & SHIFT_PRESSED) && k->wVirtualKeyCode == '2') {
        if ((in = Push(type, ctrl)) != NULL) {
            in->ch = ' ';
            in->mods &= ~(unsigned)TUI_SHIFT;
        }
        return;
    }
    /* 絵文字などは、サロゲートの前半と後半の間に文字の無いキーイベントが挟まることがある。
       前半を捨てないよう、ここで抜ける。 */
    if (!ch && !isCtrl) {
        return;
    }
    if (up && ch >= 0xD800 && ch < 0xE000) {
        return;   /* サロゲートの組み立ては押したイベントだけで行う */
    }
    if (ch >= 0xD800 && ch < 0xDC00) {
        highSurrogate = (wchar_t)ch;
        return;
    }
    if (ch >= 0xDC00 && ch < 0xE000) {
        if (!highSurrogate) {
            return;
        }
        ch = 0x10000 + (((unsigned)highSurrogate - 0xD800) << 10) + (ch - 0xDC00);
    }
    highSurrogate = 0;
    if ((ctrl & RIGHT_ALT_PRESSED) && isCtrl && ch >= 32) {
        ctrl &= ~(DWORD)(RIGHT_ALT_PRESSED | LEFT_CTRL_PRESSED);   /* AltGrによる文字入力 */
    } else if (isCtrl && ch < 32) {
        /* 制御文字になっているので、元のキーの文字へ戻す。 */
        WORD vk = k->wVirtualKeyCode;
        if (vk >= 'A' && vk <= 'Z') {
            ch = (unsigned)(vk - 'A' + 'a');
        } else if (vk) {
            ch = MapVirtualKeyW(vk, MAPVK_VK_TO_CHAR) & 0x7FFF;
        } else if (ch) {
            ch += ch < 27 ? 0x60 : 0x40;
        }
    }
    if (ch < 32) {
        return;   /* Shift単体など、文字を持たないキー */
    }
    if ((in = Push(type, ctrl)) != NULL) {
        in->ch = ch;
        in->mods &= ~(unsigned)TUI_SHIFT;   /* Shiftは文字に反映済み(Linuxの端末と揃える) */
    }
}

static void DecodeMouse(const MOUSE_EVENT_RECORD *m)
{
    static const struct {
        DWORD bit;
        int button;
    } map[] = {{FROM_LEFT_1ST_BUTTON_PRESSED, 1}, {FROM_LEFT_2ND_BUTTON_PRESSED, 2}, {RIGHTMOST_BUTTON_PRESSED, 3}};

    CONSOLE_SCREEN_BUFFER_INFO info;
    int x = m->dwMousePosition.X, y = m->dwMousePosition.Y;
    TuiInput *in = NULL;
    size_t i;

    /* 座標はバッファ基準で届くので、表示範囲の左上を引く。 */
    if (GetConsoleScreenBufferInfo(hOut, &info)) {
        x -= info.srWindow.Left;
        y -= info.srWindow.Top;
    }
    if (m->dwEventFlags & MOUSE_WHEELED) {
        in = Push(TUI_IN_WHEEL, m->dwControlKeyState);
        if (in) {
            in->x = x;
            in->y = y;
            in->delta = (short)HIWORD(m->dwButtonState) > 0 ? 120 : -120;
        }
        return;
    }
    if (m->dwEventFlags & MOUSE_MOVED) {
        in = Push(TUI_IN_MOTION, m->dwControlKeyState);
        if (in) {
            in->x = x;
            in->y = y;
        }
        return;
    }
    if (m->dwEventFlags & ~(DWORD)DOUBLE_CLICK) {
        return;
    }
    for (i = 0; i < sizeof map / sizeof map[0]; i++) {
        if (!((buttons ^ m->dwButtonState) & map[i].bit)) {
            continue;
        }
        in = Push(m->dwButtonState & map[i].bit ? TUI_IN_PRESS : TUI_IN_RELEASE, m->dwControlKeyState);
        if (in) {
            in->x = x;
            in->y = y;
            in->button = map[i].button;
        }
    }
    buttons = m->dwButtonState;
}

static int Poll(TuiInput *result)
{
    while (qCount == 0) {
        INPUT_RECORD rec;
        DWORD n;
        int w, h;
        if (WindowSize(hOut, &w, &h) && (w != scrW || h != scrH)) {
            FitBuffer(w, h);
            scrW = w;
            scrH = h;
            Push(TUI_IN_RESIZE, 0);
            break;
        }
        if (!GetNumberOfConsoleInputEvents(hIn, &n) || n == 0) {
            return 0;
        }
        if (!ReadConsoleInputW(hIn, &rec, 1, &n) || n == 0) {
            return 0;
        }
        if (rec.EventType == KEY_EVENT) {
            int i, count = rec.Event.KeyEvent.wRepeatCount;
            for (i = 0; i < count || i == 0; i++) {
                if (i == 8) {
                    break;
                }
                DecodeKey(&rec.Event.KeyEvent);
            }
        } else if (rec.EventType == MOUSE_EVENT) {
            DecodeMouse(&rec.Event.MouseEvent);
        } else if (rec.EventType == FOCUS_EVENT) {
            TuiInput *in = Push(TUI_IN_FOCUS, 0);
            if (in) {
                in->button = rec.Event.FocusEvent.bSetFocus ? 1 : 0;
            }
        }
    }
    *result = queue[qHead];
    qHead = (qHead + 1) % (int)(sizeof queue / sizeof queue[0]);
    qCount--;
    return 1;
}

/* ---------------------------------------------------------- クリップボード */

static int OpenClip(void)
{
    int i;
    for (i = 0; i < 10; i++) {                   /* 他のアプリケーションが開いている間は失敗する */
        if (OpenClipboard(NULL)) {
            return 1;
        }
        Sleep(10);
    }
    return 0;
}

/* 改行はLFからCRLFにする */
static void SetClipboard(const char *s, size_t n)
{
    int len = n ? MultiByteToWideChar(CP_UTF8, 0, s, (int)n, NULL, 0) : 0;
    wchar_t *w = (wchar_t *)malloc(((size_t)len + 1) * sizeof(wchar_t));
    HGLOBAL g;
    wchar_t *p;
    int i, lf = 0;
    if (!w) {
        return;
    }
    if (len) {
        MultiByteToWideChar(CP_UTF8, 0, s, (int)n, w, len);
    }
    for (i = 0; i < len; i++) {
        lf += w[i] == L'\n' && (i == 0 || w[i - 1] != L'\r');
    }
    if ((g = GlobalAlloc(GMEM_MOVEABLE, ((size_t)len + (size_t)lf + 1) * sizeof(wchar_t))) &&
        (p = (wchar_t *)GlobalLock(g))) {
        for (i = 0; i < len; i++) {
            if (w[i] == L'\n' && (i == 0 || w[i - 1] != L'\r')) {
                *p++ = L'\r';
            }
            *p++ = w[i];
        }
        *p = 0;
        GlobalUnlock(g);
        if (OpenClip()) {
            EmptyClipboard();
            if (SetClipboardData(CF_UNICODETEXT, g)) {
                g = NULL;    /* 渡したものはOSが持つ */
            }
            CloseClipboard();
        }
    }
    if (g) {
        GlobalFree(g);
    }
    free(w);
}

/* 改行はCRLFからLFにする */
static char *GetClipboard(void)
{
    HANDLE h;
    const wchar_t *w;
    char *s = NULL;
    if (!OpenClip()) {
        return NULL;
    }
    if ((h = GetClipboardData(CF_UNICODETEXT)) && (w = (const wchar_t *)GlobalLock(h))) {
        int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, NULL, 0, NULL, NULL);
        if (n > 0 && (s = (char *)malloc((size_t)n))) {
            char *p = s, *q = s;
            WideCharToMultiByte(CP_UTF8, 0, w, -1, s, n, NULL, NULL);
            for (; *p; p++) {
                if (!(*p == '\r' && p[1] == '\n')) {
                    *q++ = *p;
                }
            }
            *q = 0;
        }
        GlobalUnlock(h);
    }
    CloseClipboard();
    return s;
}

/* 曖昧な幅の文字を1つ書き、カーソルがいくつ進んだかをコンソールから読む。 */
static int Ambiguous(void)
{
    CONSOLE_SCREEN_BUFFER_INFO info;
    COORD home = {0, 0};
    DWORD done;
    int width = 1;
    SetConsoleCursorPosition(hOut, home);
    if (WriteConsoleW(hOut, L"\x2500", 1, &done, NULL) && GetConsoleScreenBufferInfo(hOut, &info)) {
        width = info.dwCursorPosition.X == 2 ? 2 : 1;
    }
    TuiVtOut_Add("\033[H\033[2K");
    Send();
    return width;
}

/*
 * sixelが使えるか(DA1)と、1セルのピクセル数(16t、14t)を問い合わせる。返事は入力として届くので、その間だけ
 * 入力をVTの並びで受け取る。DA1の返事か、待つ時間が過ぎるまで読む。その間に打ったキーは捨てる。
 */
static int Graphics(int *cw, int *ch)
{
    DWORD mode, start = GetTickCount();
    char seq[64];
    int n = 0, sixel = 0, ww = 0, wh = 0, done = 0;
    if (!GetConsoleMode(hIn, &mode) || !SetConsoleMode(hIn, mode | ENABLE_VIRTUAL_TERMINAL_INPUT)) {
        return 0;
    }
    TuiVtOut_Add(TUI_VT_GRAPHICS_QUERY);
    Send();
    while (!done && GetTickCount() - start < 500) {
        INPUT_RECORD rec;
        DWORD got;
        char c;
        if (WaitForSingleObject(hIn, 100) != WAIT_OBJECT_0) {
            continue;
        }
        if (!ReadConsoleInputW(hIn, &rec, 1, &got) || got == 0) {
            break;
        }
        if (rec.EventType != KEY_EVENT || !rec.Event.KeyEvent.bKeyDown || !rec.Event.KeyEvent.uChar.UnicodeChar ||
            rec.Event.KeyEvent.uChar.UnicodeChar > 0x7E) {
            continue;
        }
        c = (char)rec.Event.KeyEvent.uChar.UnicodeChar;
        if (n == 0 && c != 0x1B) {
            continue;
        }
        if (n >= (int)sizeof seq - 1) {
            n = 0;
            continue;
        }
        seq[n++] = c;
        seq[n] = 0;
        if (n == 2 && c != '[') {
            n = 0;
            continue;
        }
        if (n > 2 && c >= 0x40 && c <= 0x7E) {
            done = TuiVtOut_GraphicsReply(seq, &sixel, cw, ch, &ww, &wh) == 1;
            n = 0;
        }
    }
    SetConsoleMode(hIn, mode);
    if ((*cw <= 0 || *ch <= 0) && ww > 0 && wh > 0) {
        *cw = ww / scrW;
        *ch = wh / scrH;
    }
    return done && sixel;
}

static void Image(int x, int y, const char *data, size_t n)
{
    TuiVtOut_Image(x, y, data, n);
}

const TuiBackend tuiConsoleBackend = {"console", 1,        Start,    Stop,         Size,         TuiVtOut_Put,
                                      Flush,     Poll,     Beep_,    SetClipboard, GetClipboard, Ambiguous,
                                      NULL,      SetTitle, Graphics, Image};
