/* tktui_text.c -- UTF-8の走査、表示幅、行分割 */
#include <string.h>
#include "tktui_int.h"

static int Decode3(const unsigned char *u, unsigned int *cp)
{
    if ((u[1] & 0xC0) != 0x80 || (u[2] & 0xC0) != 0x80) return 0;
    *cp = (u[0] & 0x0Fu) << 12 | (u[1] & 0x3Fu) << 6 | (u[2] & 0x3Fu);
    return 1;
}

/*
 * Tcl 8.6はBMP外の文字をサロゲートペアの3バイト表現2つで持つことがあるため、
 * 通常の4バイト表現と両方を1文字として扱う。不正なバイトは1バイトずつ読む。
 */
int TuiUtf_Next(const char *s, const char *end, unsigned int *cp)
{
    const unsigned char *u = (const unsigned char *)s;
    long n = (long)(end - s);
    unsigned int lo;

    *cp = u[0];
    if (u[0] < 0x80) return 1;
    if (u[0] >= 0xC0 && u[0] < 0xE0 && n >= 2 && (u[1] & 0xC0) == 0x80) {
        *cp = (u[0] & 0x1Fu) << 6 | (u[1] & 0x3Fu);
        return 2;
    }
    if (u[0] >= 0xE0 && u[0] < 0xF0 && n >= 3 && Decode3(u, cp)) {
        if (*cp >= 0xD800 && *cp < 0xDC00 && n >= 6 && (u[3] & 0xF0) == 0xE0
            && Decode3(u + 3, &lo) && lo >= 0xDC00 && lo < 0xE000) {
            *cp = 0x10000 + ((*cp - 0xD800) << 10) + (lo - 0xDC00);
            return 6;
        }
        return 3;
    }
    if (u[0] >= 0xF0 && u[0] < 0xF8 && n >= 4 && (u[1] & 0xC0) == 0x80
        && (u[2] & 0xC0) == 0x80 && (u[3] & 0xC0) == 0x80) {
        *cp = (u[0] & 7u) << 18 | (u[1] & 0x3Fu) << 12 | (u[2] & 0x3Fu) << 6 | (u[3] & 0x3Fu);
        return 4;
    }
    *cp = u[0];
    return 1;
}

int TuiUtf_Encode(unsigned int cp, char *b)
{
    int n = 0;
    if (cp < 0x80) b[n++] = (char)cp;
    else if (cp < 0x800) {
        b[n++] = (char)(0xC0 | cp >> 6);
        b[n++] = (char)(0x80 | (cp & 0x3F));
    } else if (cp < 0x10000) {
        b[n++] = (char)(0xE0 | cp >> 12);
        b[n++] = (char)(0x80 | (cp >> 6 & 0x3F));
        b[n++] = (char)(0x80 | (cp & 0x3F));
    } else {
        b[n++] = (char)(0xF0 | cp >> 18);
        b[n++] = (char)(0x80 | (cp >> 12 & 0x3F));
        b[n++] = (char)(0x80 | (cp >> 6 & 0x3F));
        b[n++] = (char)(0x80 | (cp & 0x3F));
    }
    b[n] = 0;
    return n;
}

int TuiUtf_Count(const char *s)
{
    const char *end = s + strlen(s);
    unsigned int cp;
    int n = 0;
    while (s < end) { s += TuiUtf_Next(s, end, &cp); n++; }
    return n;
}

const char *TuiUtf_At(const char *s, int index)
{
    const char *end = s + strlen(s);
    unsigned int cp;
    while (s < end && index-- > 0) s += TuiUtf_Next(s, end, &cp);
    return s;
}

typedef struct Range { unsigned int lo, hi; } Range;

static int InRanges(const Range *r, int n, unsigned int cp)
{
    int lo = 0, hi = n - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        if (cp < r[mid].lo) hi = mid - 1;
        else if (cp > r[mid].hi) lo = mid + 1;
        else return 1;
    }
    return 0;
}

/*
 * wcwidth()はOSごとに結果が違いWindowsには無いため、自前の表を使う。
 * East Asian Ambiguous(罫線や○など)は1桁とみなす。
 */
int TuiUtf_CharWidth(unsigned int cp)
{
    static const Range zero[] = {
        {0x0300, 0x036F}, {0x0483, 0x0489}, {0x0591, 0x05BD}, {0x0610, 0x061A},
        {0x064B, 0x065F}, {0x0E31, 0x0E31}, {0x0E34, 0x0E3A}, {0x0E47, 0x0E4E},
        {0x1AB0, 0x1AFF}, {0x1DC0, 0x1DFF}, {0x200B, 0x200F}, {0x202A, 0x202E},
        {0x2060, 0x2064}, {0x20D0, 0x20FF}, {0x302A, 0x302D}, {0x3099, 0x309A},
        {0xFE00, 0xFE0F}, {0xFE20, 0xFE2F}, {0xFEFF, 0xFEFF}, {0xE0100, 0xE01EF}
    };
    static const Range wide[] = {
        {0x1100, 0x115F}, {0x231A, 0x231B}, {0x2329, 0x232A}, {0x23E9, 0x23EC},
        {0x23F0, 0x23F0}, {0x23F3, 0x23F3}, {0x25FD, 0x25FE}, {0x2614, 0x2615},
        {0x2648, 0x2653}, {0x267F, 0x267F}, {0x2693, 0x2693}, {0x26A1, 0x26A1},
        {0x26AA, 0x26AB}, {0x26BD, 0x26BE}, {0x26C4, 0x26C5}, {0x26CE, 0x26CE},
        {0x26D4, 0x26D4}, {0x26EA, 0x26EA}, {0x26F2, 0x26F3}, {0x26F5, 0x26F5},
        {0x26FA, 0x26FA}, {0x26FD, 0x26FD}, {0x2705, 0x2705}, {0x270A, 0x270B},
        {0x2728, 0x2728}, {0x274C, 0x274C}, {0x274E, 0x274E}, {0x2753, 0x2755},
        {0x2757, 0x2757}, {0x2795, 0x2797}, {0x27B0, 0x27B0}, {0x27BF, 0x27BF},
        {0x2B1B, 0x2B1C}, {0x2B50, 0x2B50}, {0x2B55, 0x2B55}, {0x2E80, 0x303E},
        {0x3041, 0x33FF}, {0x3400, 0x4DBF}, {0x4E00, 0xA4CF}, {0xA960, 0xA97F},
        {0xAC00, 0xD7A3}, {0xF900, 0xFAFF}, {0xFE10, 0xFE19}, {0xFE30, 0xFE6F},
        {0xFF01, 0xFF60}, {0xFFE0, 0xFFE6}, {0x16FE0, 0x18DFF}, {0x1AFF0, 0x1B2FF},
        {0x1F004, 0x1F004}, {0x1F0CF, 0x1F0CF}, {0x1F18E, 0x1F18E}, {0x1F191, 0x1F19A},
        {0x1F200, 0x1F320}, {0x1F32D, 0x1F335}, {0x1F337, 0x1F37C}, {0x1F37E, 0x1F393},
        {0x1F3A0, 0x1F3CA}, {0x1F3CF, 0x1F3D3}, {0x1F3E0, 0x1F3F0}, {0x1F3F4, 0x1F3F4},
        {0x1F3F8, 0x1F43E}, {0x1F440, 0x1F440}, {0x1F442, 0x1F4FC}, {0x1F4FF, 0x1F53D},
        {0x1F54B, 0x1F54E}, {0x1F550, 0x1F567}, {0x1F57A, 0x1F57A}, {0x1F595, 0x1F596},
        {0x1F5A4, 0x1F5A4}, {0x1F5FB, 0x1F64F}, {0x1F680, 0x1F6C5}, {0x1F6CC, 0x1F6CC},
        {0x1F6D0, 0x1F6D2}, {0x1F6D5, 0x1F6DF}, {0x1F6EB, 0x1F6EC}, {0x1F6F4, 0x1F6FC},
        {0x1F7E0, 0x1F7EB}, {0x1F90C, 0x1F93A}, {0x1F93C, 0x1F945}, {0x1F947, 0x1FAFF},
        {0x20000, 0x3FFFD}
    };
    if (cp < 0x300) return 1;
    if (InRanges(zero, (int)(sizeof zero / sizeof zero[0]), cp)) return 0;
    return InRanges(wide, (int)(sizeof wide / sizeof wide[0]), cp) ? 2 : 1;
}

int TuiUtf_Width(const char *s, int bytes)
{
    const char *end = s + bytes;
    unsigned int cp;
    int w = 0;
    while (s < end) {
        s += TuiUtf_Next(s, end, &cp);
        w += TuiUtf_CharWidth(cp);
    }
    return w;
}

static void AddLine(TextLayout *tl, int *cap, const char *s, const char *e)
{
    TextLine *ln;
    if (tl->count == *cap) {
        *cap = *cap ? *cap * 2 : 4;
        tl->lines = (TextLine *)ckrealloc((char *)tl->lines, sizeof(TextLine) * (size_t)*cap);
    }
    ln = &tl->lines[tl->count++];
    ln->s = s;
    ln->bytes = (int)(e - s);
    ln->width = TuiUtf_Width(s, ln->bytes);
    if (ln->width > tl->width) tl->width = ln->width;
}

void TuiText_Layout(TextLayout *tl, const char *s, int wrap)
{
    const char *end = s + strlen(s), *line = s, *p = s, *space = NULL;
    int cap = 0, width = 0;

    tl->lines = NULL;
    tl->count = tl->width = 0;
    if (!*s) return;
    while (p < end) {
        unsigned int cp;
        int n = TuiUtf_Next(p, end, &cp), cw = TuiUtf_CharWidth(cp);
        if (cp == '\n') {
            AddLine(tl, &cap, line, p);
            line = p = p + n;
            width = 0;
            space = NULL;
            continue;
        }
        if (wrap > 0 && width + cw > wrap && p > line) {
            if (cp == ' ') {               /* 行末にかかった空白は捨てる */
                AddLine(tl, &cap, line, p);
                line = p = p + 1;
            } else if (space && cw == 1) { /* 全角文字は単語境界を待たず折り返す */
                AddLine(tl, &cap, line, space);
                line = p = space + 1;
            } else {
                AddLine(tl, &cap, line, p);
                line = p;
            }
            width = 0;
            space = NULL;
            continue;
        }
        if (cp == ' ') space = p;
        width += cw;
        p += n;
    }
    AddLine(tl, &cap, line, end);
}

void TuiText_Free(TextLayout *tl)
{
    if (tl->lines) ckfree((char *)tl->lines);
    tl->lines = NULL;
    tl->count = tl->width = 0;
}
