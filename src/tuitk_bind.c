/*
 * tuitk_bind.c -- bind / bindtags / event
 *
 * Tkと同じく、1つのタグにつき最も限定的な束縛を1つ選び、bindtagsの順に実行する。
 */
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "tuitk_int.h"

#define MAX_SEQ 8
#define MOD_MASK (TUI_SHIFT | TUI_CONTROL | TUI_ALT | 0x1F00u)

typedef struct Pat {
    EvType type;
    unsigned mods;
    int count;             /* Double=2, Triple=3 */
    int button;            /* 0は任意 */
    char name[32];         /* keysymまたは仮想イベント名。空なら任意 */
} Pat;

typedef struct Binding {
    struct Binding *next;
    Pat seq[MAX_SEQ];
    int n;
    Tcl_Obj *script;
} Binding;

/* 複数イベントの並び(<Control-x><Control-s>等)を照合するための直近の履歴。[0]が最新。 */
static Ev history[MAX_SEQ];

/* ---------------------------------------------------------------- keysym */

static const struct {
    const char *name;
    unsigned ch;
} punct[] = {{"space", ' '},       {"exclam", '!'},     {"quotedbl", '"'},     {"numbersign", '#'},
             {"dollar", '$'},      {"percent", '%'},    {"ampersand", '&'},    {"apostrophe", '\''},
             {"quoteright", '\''}, {"parenleft", '('},  {"parenright", ')'},   {"asterisk", '*'},
             {"plus", '+'},        {"comma", ','},      {"minus", '-'},        {"period", '.'},
             {"slash", '/'},       {"colon", ':'},      {"semicolon", ';'},    {"less", '<'},
             {"equal", '='},       {"greater", '>'},    {"question", '?'},     {"at", '@'},
             {"bracketleft", '['}, {"backslash", '\\'}, {"bracketright", ']'}, {"asciicircum", '^'},
             {"underscore", '_'},  {"grave", '`'},      {"quoteleft", '`'},    {"braceleft", '{'},
             {"bar", '|'},         {"braceright", '}'}, {"asciitilde", '~'},   {NULL, 0}};

/* 文字を持たないキー。後半は端末からは届かないが、束縛の記述は受け付ける。 */
static const char *const specials[] = {
    "Return",    "Tab",        "BackSpace", "Escape",    "Delete",      "Insert",       "Home",
    "End",       "Prior",      "Next",      "Up",        "Down",        "Left",         "Right",
    "KP_Enter",  "KP_0",       "KP_1",      "KP_2",      "KP_3",        "KP_4",         "KP_5",
    "KP_6",      "KP_7",       "KP_8",      "KP_9",      "KP_Add",      "KP_Subtract",  "KP_Multiply",
    "KP_Divide", "KP_Decimal", "KP_Home",   "KP_End",    "KP_Prior",    "KP_Next",      "KP_Up",
    "KP_Down",   "KP_Left",    "KP_Right",  "KP_Insert", "KP_Delete",   "ISO_Left_Tab", "Shift_L",
    "Shift_R",   "Control_L",  "Control_R", "Alt_L",     "Alt_R",       "Meta_L",       "Meta_R",
    "Super_L",   "Super_R",    "Caps_Lock", "Num_Lock",  "Scroll_Lock", "Pause",        "Print",
    "Break",     "Menu",       "Linefeed",  "Clear",     "Select",      "Execute",      "Undo",
    "Redo",      "Find",       "Cancel",    "Help",      "Mode_switch", "Multi_key",    "Kanji",
    "Henkan",    "Muhenkan",   NULL};

const char *TuiKeysym_FromChar(unsigned int cp, char *buf)
{
    int i;
    for (i = 0; punct[i].name; i++) {
        if (punct[i].ch == cp) {
            return punct[i].name;
        }
    }
    if (cp < 0x80) {
        buf[0] = (char)cp;
        buf[1] = 0;
    } else {
        sprintf(buf, "U%04X", cp & 0x1FFFFF);
    }
    return buf;
}

unsigned int TuiKeysym_ToChar(const char *s)
{
    int i;
    for (i = 0; punct[i].name; i++) {
        if (strcmp(punct[i].name, s) == 0) {
            return punct[i].ch;
        }
    }
    if (s[0] == 'U' && strlen(s) >= 5 && strspn(s + 1, "0123456789ABCDEFabcdef") == strlen(s + 1)) {
        return (unsigned)strtoul(s + 1, NULL, 16);
    }
    if (*s && TuiUtf_Count(s) == 1) {
        unsigned int cp;
        TuiUtf_Next(s, s + strlen(s), &cp);
        return cp;
    }
    return 0;
}

static int ValidKeysym(const char *s, char *out, size_t size)
{
    int i;
    unsigned ch;
    if (!*s || strlen(s) >= size) {
        return 0;
    }
    strcpy(out, s);
    for (i = 0; specials[i]; i++) {
        if (strcmp(specials[i], s) == 0) {
            return 1;
        }
    }
    if (s[0] == 'F' && isdigit((unsigned char)s[1])) {
        int n = atoi(s + 1);
        return n >= 1 && n <= 35;
    }
    if ((ch = TuiKeysym_ToChar(s)) != 0) {
        char buf[16];
        strcpy(out, TuiKeysym_FromChar(ch, buf));   /* 表記ゆれを正規形に揃える */
        return 1;
    }
    return 0;
}

/* ------------------------------------------------------ パターンの解析 */

static const struct {
    const char *name;
    EvType type;
} evNames[] = {    /* 同じ種類では先に書いたものを正規名として表示に使う。 */
               {"Key", EV_KEY},           {"KeyPress", EV_KEY},          {"KeyRelease", EV_KEYREL},
               {"Button", EV_BUTTON},     {"ButtonPress", EV_BUTTON},    {"ButtonRelease", EV_BUTTONREL},
               {"Motion", EV_MOTION},     {"Enter", EV_ENTER},           {"Leave", EV_LEAVE},
               {"FocusIn", EV_FOCUSIN},   {"FocusOut", EV_FOCUSOUT},     {"Configure", EV_CONFIGURE},
               {"Map", EV_MAP},           {"Unmap", EV_UNMAP},           {"Destroy", EV_DESTROY},
               {"Expose", EV_EXPOSE},     {"Visibility", EV_VISIBILITY}, {"MouseWheel", EV_WHEEL},
               {"Activate", EV_ACTIVATE}, {"Deactivate", EV_DEACTIVATE}, {NULL, EV_NONE}};

static const struct {
    const char *name;
    unsigned mask;
    int count;
} modNames[] = {{"Control", TUI_CONTROL, 0},
                {"Shift", TUI_SHIFT, 0},
                {"Alt", TUI_ALT, 0},
                {"Meta", TUI_ALT, 0},
                {"M", TUI_ALT, 0},
                {"Mod1", TUI_ALT, 0},
                {"M1", TUI_ALT, 0},
                {"Option", TUI_ALT, 0},
                /* 端末では区別できない修飾は、決して一致しないビットに割り当てる。 */
                {"Lock", 0x10000, 0},
                {"Command", 0x10000, 0},
                {"Extended", 0x10000, 0},
                {"Mod2", 0x10000, 0},
                {"M2", 0x10000, 0},
                {"Mod3", 0x10000, 0},
                {"M3", 0x10000, 0},
                {"Mod4", 0x10000, 0},
                {"M4", 0x10000, 0},
                {"Mod5", 0x10000, 0},
                {"M5", 0x10000, 0},
                {"Button1", 0x100, 0},
                {"B1", 0x100, 0},
                {"Button2", 0x200, 0},
                {"B2", 0x200, 0},
                {"Button3", 0x400, 0},
                {"B3", 0x400, 0},
                {"Button4", 0x800, 0},
                {"B4", 0x800, 0},
                {"Button5", 0x1000, 0},
                {"B5", 0x1000, 0},
                {"Double", 0, 2},
                {"Triple", 0, 3},
                {"Quadruple", 0, 4},
                {"Any", 0, 0},
                {NULL, 0, 0}};

static const char *EvName(EvType t)
{
    int i;
    for (i = 0; evNames[i].name; i++) {
        if (evNames[i].type == t) {
            return evNames[i].name;
        }
    }
    return "";
}

/* "<"と">"の間を1つ読む。 */
static int ParseAngle(Tcl_Interp *interp, const char *s, size_t len, Pat *p)
{
    char tok[64];
    size_t i = 0;
    int k;

    p->count = 1;
    for (;;) {
        size_t n = 0;
        while (i < len && (s[i] == ' ' || (s[i] == '-' && i + 1 < len))) {
            i++;
        }
        if (i >= len) {
            break;
        }
        if (s[i] == '-') {
            strcpy(tok, "-");
            i++;
        } else {
            while (i < len && s[i] != '-' && s[i] != ' ' && n < sizeof tok - 1) {
                tok[n++] = s[i++];
            }
            tok[n] = 0;
        }
        if (p->type == EV_NONE) {
            for (k = 0; modNames[k].name && strcmp(modNames[k].name, tok) != 0; k++) {
            }
            /* "<Button1>"のように修飾で終わる場合も、Tk同様に修飾として扱う。 */
            if (modNames[k].name) {
                p->mods |= modNames[k].mask;
                if (modNames[k].count) {
                    p->count = modNames[k].count;
                }
                continue;
            }
            for (k = 0; evNames[k].name && strcmp(evNames[k].name, tok) != 0; k++) {
            }
            if (evNames[k].name) {
                p->type = evNames[k].type;
                continue;
            }
            if (tok[0] >= '1' && tok[0] <= '5' && !tok[1]) {
                p->type = EV_BUTTON;
                p->button = tok[0] - '0';
                continue;
            }
            p->type = EV_KEY;
        }
        if (p->type == EV_BUTTON || p->type == EV_BUTTONREL) {
            if (tok[0] < '1' || tok[0] > '5' || tok[1]) {
                Tcl_SetObjResult(interp, Tcl_ObjPrintf("bad button number \"%s\"", tok));
                return TCL_ERROR;
            }
            p->button = tok[0] - '0';
        } else if (p->type == EV_KEY || p->type == EV_KEYREL) {
            if (!ValidKeysym(tok, p->name, sizeof p->name)) {
                Tcl_SetObjResult(interp, Tcl_ObjPrintf("bad event type or keysym \"%s\"", tok));
                return TCL_ERROR;
            }
        } else {
            Tcl_SetObjResult(interp, Tcl_ObjPrintf("specified keysym \"%s\" for non-key event", tok));
            return TCL_ERROR;
        }
    }
    if (p->type == EV_NONE) {
        Tcl_SetObjResult(interp, Tcl_NewStringObj("no event type or button # or keysym", -1));
        return TCL_ERROR;
    }
    return TCL_OK;
}

static int ParseSeq(Tcl_Interp *interp, const char *s, Pat *seq, int *count)
{
    int n = 0;
    const char *end = s + strlen(s);

    while (*s) {
        Pat *p = &seq[n];
        if (n == MAX_SEQ) {
            Tcl_SetObjResult(interp, Tcl_NewStringObj("event sequence is too long", -1));
            return TCL_ERROR;
        }
        memset(p, 0, sizeof *p);
        p->count = 1;
        if (s[0] == '<' && s[1] == '<') {
            const char *e = strstr(s, ">>");
            if (!e || e == s + 2 || (size_t)(e - s - 2) >= sizeof p->name) {
                Tcl_SetObjResult(interp, Tcl_ObjPrintf("virtual event \"%s\" is badly formed", s));
                return TCL_ERROR;
            }
            p->type = EV_VIRTUAL;
            memcpy(p->name, s + 2, (size_t)(e - s - 2));
            s = e + 2;
            if (n > 0 || *s) {
                Tcl_SetObjResult(interp, Tcl_NewStringObj("virtual events may not be composed", -1));
                return TCL_ERROR;
            }
        } else if (s[0] == '<') {
            const char *e = strchr(s + 1, '>');
            if (e && e == s + 1 && e[1] == '>') {
                e++;
            }
            if (!e) {
                Tcl_SetObjResult(interp, Tcl_NewStringObj("missing \">\" in binding", -1));
                return TCL_ERROR;
            }
            if (ParseAngle(interp, s + 1, (size_t)(e - s - 1), p) != TCL_OK) {
                return TCL_ERROR;
            }
            s = e + 1;
        } else {
            unsigned int cp;
            char buf[16];
            s += TuiUtf_Next(s, end, &cp);
            p->type = EV_KEY;
            strcpy(p->name, TuiKeysym_FromChar(cp, buf));
        }
        n++;
    }
    if (n == 0) {
        Tcl_SetObjResult(interp, Tcl_NewStringObj("no events specified in binding", -1));
        return TCL_ERROR;
    }
    *count = n;
    return TCL_OK;
}

static Tcl_Obj *FormatSeq(const Pat *seq, int n)
{
    static const struct {
        unsigned mask;
        const char *name;
    } mods[] = {{TUI_CONTROL, "Control-"},
                {TUI_SHIFT, "Shift-"},
                {TUI_ALT, "Mod1-"},
                {0x100, "B1-"},
                {0x200, "B2-"},
                {0x400, "B3-"},
                {0x800, "B4-"},
                {0x1000, "B5-"},
                {0x10000, "Lock-"}};

    Tcl_Obj *o = Tcl_NewObj();
    int i;
    size_t k;
    for (i = 0; i < n; i++) {
        const Pat *p = &seq[i];
        if (p->type == EV_VIRTUAL) {
            Tcl_AppendStringsToObj(o, "<<", p->name, ">>", (char *)NULL);
            continue;
        }
        if (p->type == EV_KEY && !p->mods && p->count == 1 && p->name[0] && !p->name[1]) {
            Tcl_AppendToObj(o, p->name, 1);
            continue;
        }
        Tcl_AppendToObj(o, "<", 1);
        for (k = 0; k < sizeof mods / sizeof mods[0]; k++) {
            if (p->mods & mods[k].mask) {
                Tcl_AppendToObj(o, mods[k].name, -1);
            }
        }
        if (p->count > 1) {
            Tcl_AppendToObj(o, p->count == 2 ? "Double-" : p->count == 3 ? "Triple-" : "Quadruple-", -1);
        }
        Tcl_AppendToObj(o, EvName(p->type), -1);
        if (p->button) {
            Tcl_AppendPrintfToObj(o, "-%d", p->button);
        }
        if (p->name[0]) {
            Tcl_AppendStringsToObj(o, "-", p->name, (char *)NULL);
        }
        Tcl_AppendToObj(o, ">", 1);
    }
    return o;
}

static int SamePat(const Pat *a, const Pat *b)
{
    return a->type == b->type && a->mods == b->mods && a->count == b->count && a->button == b->button &&
           strcmp(a->name, b->name) == 0;
}

static int SameSeq(const Pat *a, int na, const Pat *b, int nb)
{
    int i;
    if (na != nb) {
        return 0;
    }
    for (i = 0; i < na; i++) {
        if (!SamePat(&a[i], &b[i])) {
            return 0;
        }
    }
    return 1;
}

/* ------------------------------------------------------------------ 照合 */

static int MatchOne(const Pat *p, const Ev *ev)
{
    if (p->type != ev->type) {
        return 0;
    }
    if (p->button && p->button != ev->button) {
        return 0;
    }
    if (p->name[0] && strcmp(p->name, ev->name) != 0) {
        return 0;
    }
    if (p->mods & ~ev->state) {
        return 0;
    }
    return p->count <= 1 || ev->count >= p->count;
}

static int MatchSeq(const Pat *seq, int n, const Ev *ev)
{
    int i, h = 1;   /* history[0]は今回のイベント自身 */
    if (!MatchOne(&seq[n - 1], ev)) {
        return 0;
    }
    for (i = n - 2; i >= 0; i--) {
        /* 間に挟まった「離す」イベントは、明示されていない限り無視する。 */
        while (h < MAX_SEQ && history[h].type == EV_BUTTONREL && seq[i].type != EV_BUTTONREL) {
            h++;
        }
        if (h >= MAX_SEQ || !MatchOne(&seq[i], &history[h])) {
            return 0;
        }
        h++;
    }
    return 1;
}

static int Bits(unsigned v)
{
    int n = 0;
    for (; v; v &= v - 1) {
        n++;
    }
    return n;
}

/* 大きいほど限定的。長さ > 回数 > 詳細指定 > 修飾の数 > 物理イベント の順に優先する。 */
static long Score(const Pat *seq, int n, int viaVirtual)
{
    long s = (long)n * 1000000L;
    int i;
    for (i = 0; i < n; i++) {
        s += seq[i].count * 100000L + (seq[i].button || seq[i].name[0] ? 10000 : 0) + Bits(seq[i].mods) * 100;
    }
    return s * 2 + !viaVirtual;
}

static Binding *FindBest(App *app, const char *tag, const Ev *ev, const char **virtualName)
{
    Tcl_HashEntry *e = Tcl_FindHashEntry(&app->bindings, tag);
    Binding *b, *best = NULL;
    long bestScore = -1, sc;

    for (b = e ? (Binding *)Tcl_GetHashValue(e) : NULL; b; b = b->next) {
        if (b->seq[0].type == EV_VIRTUAL && ev->type != EV_VIRTUAL) {
            /* 仮想イベントに物理イベントが割り当てられていれば、それとも照合する。 */
            Tcl_HashEntry *ve = Tcl_FindHashEntry(&app->virtuals, b->seq[0].name);
            Tcl_Size n, i;
            Tcl_Obj **v;
            if (!ve || Tcl_ListObjGetElements(NULL, (Tcl_Obj *)Tcl_GetHashValue(ve), &n, &v) != TCL_OK) {
                continue;
            }
            for (i = 0; i < n; i++) {
                Pat seq[MAX_SEQ];
                int count;
                if (ParseSeq(app->interp, Tcl_GetString(v[i]), seq, &count) != TCL_OK) {
                    continue;
                }
                if (MatchSeq(seq, count, ev) && (sc = Score(seq, count, 1)) > bestScore) {
                    best = b;
                    bestScore = sc;
                    *virtualName = b->seq[0].name;
                }
            }
        } else if (MatchSeq(b->seq, b->n, ev) && (sc = Score(b->seq, b->n, 0)) > bestScore) {
            best = b;
            bestScore = sc;
            *virtualName = NULL;
        }
    }
    return best;
}

/* ------------------------------------------------------------------ 置換 */

static void AppendQuoted(Tcl_DString *ds, const char *s)
{
    int flags;
    Tcl_Size n = Tcl_ScanElement(s, &flags), old = Tcl_DStringLength(ds);
    Tcl_DStringSetLength(ds, old + n);
    n = Tcl_ConvertElement(s, Tcl_DStringValue(ds) + old, flags | TCL_DONT_USE_BRACES);
    Tcl_DStringSetLength(ds, old + n);
}

/* %N。文字はコードポイント、それ以外はXの番号。 */
static int KeysymNumber(const Ev *ev)
{
    static const struct {
        const char *name;
        int n;
    } map[] = {{"BackSpace", 0xFF08}, {"Tab", 0xFF09}, {"Return", 0xFF0D}, {"Escape", 0xFF1B}, {"Home", 0xFF50},
               {"Left", 0xFF51},      {"Up", 0xFF52},  {"Right", 0xFF53},  {"Down", 0xFF54},   {"Prior", 0xFF55},
               {"Next", 0xFF56},      {"End", 0xFF57}, {"Insert", 0xFF63}, {"Delete", 0xFFFF}};

    size_t i;
    int f;
    if (ev->ch) {
        return ev->ch < 0x100 ? (int)ev->ch : (int)(0x1000000 + ev->ch);
    }
    for (i = 0; i < sizeof map / sizeof map[0]; i++) {
        if (strcmp(map[i].name, ev->name) == 0) {
            return map[i].n;
        }
    }
    return sscanf(ev->name, "F%d", &f) == 1 ? 0xFFBD + f : 0;
}

/* %T。Xのイベント番号に合わせる(Pythonのevent.typeなどで使われる)。EvTypeの順。 */
static const int xTypes[] = {0, 2, 3, 4, 5, 6, 7, 8, 9, 10, 22, 19, 18, 17, 12, 15, 38, 36, 37, 35};

static Tcl_Obj *Expand(Win *w, const Ev *ev, const char *s)
{
    static unsigned long serial;
    Tcl_DString ds;
    Tcl_Obj *res;
    int wx, wy, cw, ch, px, py;
    int pointer = ev->type == EV_KEY || ev->type == EV_KEYREL || ev->type == EV_BUTTON || ev->type == EV_BUTTONREL ||
                  ev->type == EV_MOTION || ev->type == EV_ENTER || ev->type == EV_LEAVE || ev->type == EV_WHEEL ||
                  ev->type == EV_VIRTUAL;
    int key = ev->type == EV_KEY || ev->type == EV_KEYREL;

    serial++;
    TuiWin_RootPos(w, &wx, &wy);
    TuiWin_Unit(w, &cw, &ch);
    TuiWin_Point(w, ev, &px, &py);
    Tcl_DStringInit(&ds);
    while (*s) {
        const char *p = strchr(s, '%');
        char buf[40], ub[8];
        const char *v = "??";
        if (!p || !p[1]) {
            Tcl_DStringAppend(&ds, s, -1);
            break;
        }
        Tcl_DStringAppend(&ds, s, (Tcl_Size)(p - s));
        s = p + 2;
#define NUM(cond, n)                                                                                                   \
    if (cond) {                                                                                                        \
        sprintf(buf, "%d", (int)(n));                                                                                  \
        v = buf;                                                                                                       \
    }                                                                                                                  \
    break
        switch (p[1]) {
        case '%':
            v = "%";
            break;
        case 'W':
            v = w->path;
            break;
        case 'T':
            sprintf(buf, "%d", xTypes[ev->type]);
            v = buf;
            break;
        case '#':
            sprintf(buf, "%lu", serial);
            v = buf;
            break;
        case 'E':
            v = "0";
            break;
        case 't': {
            Tcl_Time t;
            Tcl_GetTime(&t);
            sprintf(buf, "%lu", ((unsigned long)t.sec * 1000UL + (unsigned long)t.usec / 1000UL) & 0x7FFFFFFFUL);
            v = buf;
            break;
        }
        case 'x':
            if (ev->type == EV_CONFIGURE) {
                NUM(1, TUI_PXX(w->x));
            }
            NUM(pointer, px);
        case 'y':
            if (ev->type == EV_CONFIGURE) {
                NUM(1, TUI_PXY(w->y));
            }
            NUM(pointer, py);
        case 'X':
            NUM(pointer, TUI_PXX(ev->rootX) + tuiUnitW / 2);
        case 'Y':
            NUM(pointer, TUI_PXY(ev->rootY) + tuiUnitH / 2);
        case 'b':
            NUM(ev->type == EV_BUTTON || ev->type == EV_BUTTONREL, ev->button);
        case 's':
            NUM(pointer, ev->state & MOD_MASK);
        case 'D':
            NUM(ev->type == EV_WHEEL, ev->delta);
        case 'w':
            NUM(ev->type == EV_CONFIGURE || ev->type == EV_EXPOSE, w->w * cw);
        case 'h':
            NUM(ev->type == EV_CONFIGURE || ev->type == EV_EXPOSE, w->h * ch);
        case 'k':
        case 'N':
            NUM(key, KeysymNumber(ev));
        case 'K':
            if (key) {
                v = ev->name;
            }
            break;
        case 'A':
            if (key) {
                /* 制御キーと組み合わせた文字は、Tk同様に制御文字として渡す。 */
                static const struct {
                    const char *name;
                    char ch;
                } ctl[] = {{"Return", '\r'}, {"Tab", '\t'}, {"BackSpace", '\b'}, {"Escape", 27}, {"Delete", 127}};

                unsigned c = ev->ch;
                size_t j;
                for (j = 0; !c && j < sizeof ctl / sizeof ctl[0]; j++) {
                    if (strcmp(ctl[j].name, ev->name) == 0) {
                        c = (unsigned)ctl[j].ch;
                    }
                }
                if ((ev->state & TUI_CONTROL) && c >= '@' && c < 0x80) {
                    c &= 0x1F;
                }
                ub[0] = 0;
                if (c) {
                    TuiUtf_Encode(c, ub);
                }
                v = ub;
            }
            break;
        case 'd':
            if (ev->type == EV_VIRTUAL) {
                v = ev->data ? ev->data : "";
            } else if (ev->type == EV_FOCUSIN || ev->type == EV_FOCUSOUT || ev->type == EV_ENTER ||
                       ev->type == EV_LEAVE) {
                v = "NotifyAncestor";
            }
            break;
        case 'm':
            if (ev->type == EV_ENTER || ev->type == EV_LEAVE) {
                v = "NotifyNormal";
            }
            break;
        case 'i':
            v = w->path;
            break;
        default:
            break;
        }
#undef NUM
        if (p[1] == '%') {
            Tcl_DStringAppend(&ds, "%", 1);
        } else {
            AppendQuoted(&ds, v);
        }
    }
    res = Tcl_NewStringObj(Tcl_DStringValue(&ds), Tcl_DStringLength(&ds));
    Tcl_DStringFree(&ds);
    return res;
}

/* ------------------------------------------------------------------ 実行 */

static Tcl_Obj *DefaultTags(Win *w)
{
    Tcl_Obj *l = Tcl_NewListObj(0, NULL);
    Win *t = TuiWin_Top(w);
    Tcl_ListObjAppendElement(NULL, l, Tcl_NewStringObj(w->path, -1));
    Tcl_ListObjAppendElement(NULL, l, Tcl_NewStringObj(w->className, -1));
    if (t != w) {
        Tcl_ListObjAppendElement(NULL, l, Tcl_NewStringObj(t->path, -1));
    }
    Tcl_ListObjAppendElement(NULL, l, Tcl_NewStringObj("all", -1));
    return l;
}

/* tags(リスト)の順に束縛を実行する。 */
void TuiBind_Fire(Win *w, Ev *ev, Tcl_Obj *tags)
{
    App *app = w->app;
    Tcl_Interp *interp = app->interp;
    Tcl_Obj **tv, *scripts[32];
    Tcl_Size nt, i;
    int n = 0, k, code;
    Tcl_InterpState saved;

    if (Tcl_InterpDeleted(interp)) {
        return;
    }
    saved = Tcl_SaveInterpState(interp, TCL_OK);
    Tcl_IncrRefCount(tags);
    Tcl_ListObjGetElements(NULL, tags, &nt, &tv);
    /* 実行中に束縛が書き換わってもよいよう、先に全タグのスクリプトを確定させる。 */
    for (i = 0; i < nt && n < 32; i++) {
        const char *vname = NULL;
        Binding *b = FindBest(app, Tcl_GetString(tv[i]), ev, &vname);
        if (!b) {
            continue;
        }
        scripts[n] = Expand(w, ev, Tcl_GetString(b->script));
        Tcl_IncrRefCount(scripts[n++]);
    }
    Tcl_DecrRefCount(tags);

    Tcl_Preserve(interp);
    Tcl_Preserve(app);
    Tcl_Preserve(w);
    for (k = 0; k < n; k++) {
        /* 途中で破棄されたウィンドウには、残りのタグを実行しない。 */
        if (Tcl_InterpDeleted(interp) || ((w->flags & WF_DEAD) && ev->type != EV_DESTROY)) {
            break;
        }
        Tcl_AllowExceptions(interp);
        code = Tcl_EvalObjEx(interp, scripts[k], TCL_EVAL_GLOBAL);
        if (code == TCL_BREAK) {
            break;
        }
        if (code != TCL_OK && code != TCL_CONTINUE) {
            if (code == TCL_ERROR) {
                Tcl_AddErrorInfo(interp, "\n    (command bound to event)");
            }
            Tcl_BackgroundException(interp, code);
            break;
        }
    }
    for (k = 0; k < n; k++) {
        Tcl_DecrRefCount(scripts[k]);
    }
    if (Tcl_InterpDeleted(interp)) {
        Tcl_DiscardInterpState(saved);
    } else {
        Tcl_RestoreInterpState(interp, saved);
    }
    Tcl_Release(w);
    Tcl_Release(app);
    Tcl_Release(interp);
}

void TuiBind_Dispatch(Win *w, Ev *ev)
{
    Tcl_Obj *tags;
    if (Tcl_InterpDeleted(w->app->interp)) {
        return;
    }
    if (ev->type == EV_KEY || ev->type == EV_BUTTON || ev->type == EV_BUTTONREL) {
        memmove(&history[1], &history[0], sizeof history - sizeof history[0]);
        history[0] = *ev;
        history[0].data = NULL;
    }
    Tcl_Preserve(w);
    if (w->wc->event) {
        w->wc->event(w, ev);
    }
    if (!(w->flags & WF_DEAD) || ev->type == EV_DESTROY) {
        tags = w->bindtags ? w->bindtags : DefaultTags(w);
        Tcl_IncrRefCount(tags);
        TuiBind_Fire(w, ev, tags);
        Tcl_DecrRefCount(tags);
    }
    Tcl_Release(w);
}

static void FreeList(Binding *b)
{
    while (b) {
        Binding *n = b->next;
        Tcl_DecrRefCount(b->script);
        ckfree((char *)b);
        b = n;
    }
}

void TuiBind_DeleteTag(App *app, const char *tag)
{
    Tcl_HashEntry *e = Tcl_FindHashEntry(&app->bindings, tag);
    if (!e) {
        return;
    }
    FreeList((Binding *)Tcl_GetHashValue(e));
    Tcl_DeleteHashEntry(e);
}

/* ウィジェット内のタグの束縛を、まとめて消す。 */
void TuiBind_DeleteParts(Win *w)
{
    App *app = w->app;
    size_t n = strlen(w->path);
    Tcl_HashSearch s;
    Tcl_HashEntry *e, *next;
    for (e = Tcl_FirstHashEntry(&app->bindings, &s); e; e = next) {
        const char *k = (const char *)Tcl_GetHashKey(&app->bindings, e);
        next = Tcl_NextHashEntry(&s);
        if (k[0] != 1 || strncmp(k + 1, w->path, n) != 0 || k[n + 1] != 1) {
            continue;
        }
        FreeList((Binding *)Tcl_GetHashValue(e));
        Tcl_DeleteHashEntry(e);
    }
}

void TuiBind_FreeAll(App *app)
{
    Tcl_HashSearch s;
    Tcl_HashEntry *e;
    for (e = Tcl_FirstHashEntry(&app->bindings, &s); e; e = Tcl_NextHashEntry(&s)) {
        FreeList((Binding *)Tcl_GetHashValue(e));
    }
    Tcl_DeleteHashTable(&app->bindings);
}

/* -------------------------------------------------------------- コマンド */

int TuiBind_Cmd(ClientData cd, Tcl_Interp *interp, int objc, Tcl_Obj *const objv[])
{
    App *app = (App *)cd;
    const char *tag, *script;
    Tcl_HashEntry *e;
    Binding *b, **pp, *head;
    Pat seq[MAX_SEQ];
    int n, isNew;

    if (objc < 2 || objc > 4) {
        Tcl_WrongNumArgs(interp, 1, objv, "window ?pattern? ?command?");
        return TCL_ERROR;
    }
    tag = Tcl_GetString(objv[1]);
    if (*tag == '.' && !TuiWin_FromObj(interp, app, objv[1])) {
        return TCL_ERROR;
    }
    e = Tcl_FindHashEntry(&app->bindings, tag);
    head = e ? (Binding *)Tcl_GetHashValue(e) : NULL;
    if (objc == 2) {
        Tcl_Obj *l = Tcl_NewListObj(0, NULL);
        for (b = head; b; b = b->next) {
            Tcl_ListObjAppendElement(NULL, l, FormatSeq(b->seq, b->n));
        }
        Tcl_SetObjResult(interp, l);
        return TCL_OK;
    }
    if (ParseSeq(interp, Tcl_GetString(objv[2]), seq, &n) != TCL_OK) {
        return TCL_ERROR;
    }
    for (b = head; b && !SameSeq(b->seq, b->n, seq, n); b = b->next) {
    }
    if (objc == 3) {
        if (b) {
            Tcl_SetObjResult(interp, b->script);
        }
        return TCL_OK;
    }
    script = Tcl_GetString(objv[3]);
    if (!*script) {
        if (!b) {
            return TCL_OK;
        }
        for (pp = &head; *pp != b; pp = &(*pp)->next) {
        }
        *pp = b->next;
        b->next = NULL;
        FreeList(b);
        if (head) {
            Tcl_SetHashValue(e, head);
        } else {
            Tcl_DeleteHashEntry(e);
        }
        return TCL_OK;
    }
    if (b) {
        Tcl_Obj *s;
        if (*script == '+') {
            s = Tcl_DuplicateObj(b->script);
            Tcl_AppendStringsToObj(s, "\n", script + 1, (char *)NULL);
        } else {
            s = objv[3];
        }
        Tcl_IncrRefCount(s);
        Tcl_DecrRefCount(b->script);
        b->script = s;
        return TCL_OK;
    }
    b = (Binding *)ckalloc(sizeof *b);
    memcpy(b->seq, seq, sizeof seq);
    b->n = n;
    b->script = *script == '+' ? Tcl_NewStringObj(script + 1, -1) : objv[3];
    Tcl_IncrRefCount(b->script);
    b->next = head;
    if (!e) {
        e = Tcl_CreateHashEntry(&app->bindings, tag, &isNew);
    }
    Tcl_SetHashValue(e, b);
    return TCL_OK;
}

int TuiBindtags_Cmd(ClientData cd, Tcl_Interp *interp, int objc, Tcl_Obj *const objv[])
{
    Win *w;
    Tcl_Size n;
    if (objc < 2 || objc > 3) {
        Tcl_WrongNumArgs(interp, 1, objv, "window ?taglist?");
        return TCL_ERROR;
    }
    if (!(w = TuiWin_FromObj(interp, (App *)cd, objv[1]))) {
        return TCL_ERROR;
    }
    if (objc == 2) {
        Tcl_SetObjResult(interp, w->bindtags ? w->bindtags : DefaultTags(w));
        return TCL_OK;
    }
    if (Tcl_ListObjLength(interp, objv[2], &n) != TCL_OK) {
        return TCL_ERROR;
    }
    if (w->bindtags) {
        Tcl_DecrRefCount(w->bindtags);
    }
    w->bindtags = NULL;
    if (n > 0) {
        w->bindtags = Tcl_DuplicateObj(objv[2]);
        Tcl_IncrRefCount(w->bindtags);
    }
    return TCL_OK;
}

static int Generate(App *app, Tcl_Interp *interp, int objc, Tcl_Obj *const objv[])
{
    static const char *const opts[] = {
        "-button", "-data", "-delta", "-keysym", "-rootx", "-rooty", "-state", "-x", "-y",
        /* ここから下は受け取るだけで効果を持たない。 */
        "-above", "-borderwidth", "-count", "-detail", "-focus", "-height", "-keycode", "-mode", "-override", "-place",
        "-root", "-sendevent", "-serial", "-subwindow", "-time", "-warp", "-when", "-width", NULL};

    enum { BUTTON, DATA, DELTA, KEYSYM, ROOTX, ROOTY, STATE, X, Y };

    Win *w;
    Pat seq[MAX_SEQ];
    Ev ev;
    int n, i, k, v, wx, wy, x = 0, y = 0, exact = 0;

    if (objc < 4 || objc % 2) {
        Tcl_WrongNumArgs(interp, 2, objv, "window event ?-option value ...?");
        return TCL_ERROR;
    }
    if (!(w = TuiWin_FromObj(interp, app, objv[2]))) {
        return TCL_ERROR;
    }
    if (ParseSeq(interp, Tcl_GetString(objv[3]), seq, &n) != TCL_OK) {
        return TCL_ERROR;
    }
    if (n != 1 || seq[0].count != 1) {
        Tcl_SetObjResult(interp, Tcl_NewStringObj("Double, Triple, or Quadruple modifier not allowed", -1));
        return TCL_ERROR;
    }
    memset(&ev, 0, sizeof ev);
    ev.type = seq[0].type;
    ev.state = seq[0].mods;
    ev.button = seq[0].button;
    ev.count = 1;
    strcpy(ev.name, seq[0].name);
    TuiWin_RootPos(w, &wx, &wy);
    ev.rootX = wx;
    ev.rootY = wy;
    for (i = 4; i < objc; i += 2) {
        Tcl_Obj *val = objv[i + 1];
        if (Tcl_GetIndexFromObj(interp, objv[i], opts, "option", 0, &k) != TCL_OK) {
            return TCL_ERROR;
        }
        if (k > Y) {
            continue;
        }
        if (k == DATA) {
            ev.data = Tcl_GetString(val);
            continue;
        }
        if (k == KEYSYM) {
            if (!ValidKeysym(Tcl_GetString(val), ev.name, sizeof ev.name)) {
                Tcl_SetObjResult(interp, Tcl_ObjPrintf("unknown keysym \"%s\"", Tcl_GetString(val)));
                return TCL_ERROR;
            }
            continue;
        }
        if (Tcl_GetIntFromObj(interp, val, &v) != TCL_OK) {
            return TCL_ERROR;
        }
        switch (k) {
        case BUTTON:
            ev.button = v;
            break;
        case DELTA:
            ev.delta = v;
            break;
        case STATE:
            ev.state |= (unsigned)v;
            break;
        case X:
            x = v;
            exact = 1;
            break;
        case Y:
            y = v;
            exact = 1;
            break;
        case ROOTX:
            ev.rootX = TuiCell_At(v, 0);
            break;
        case ROOTY:
            ev.rootY = TuiCell_At(v, 1);
            break;
        }
    }
    if (exact) {
        TuiWin_SetPoint(w, &ev, x, y);
    }
    if (ev.type == EV_KEY || ev.type == EV_KEYREL) {
        ev.ch = TuiKeysym_ToChar(ev.name);
        /* Tkと同じく、キーイベントはフォーカスのあるウィンドウへ向かう。 */
        if (app->focus) {
            w = app->focus;
        }
    }
    TuiBind_Dispatch(w, &ev);
    return TCL_OK;
}

int TuiEvent_Cmd(ClientData cd, Tcl_Interp *interp, int objc, Tcl_Obj *const objv[])
{
    static const char *const subs[] = {"add", "delete", "generate", "info", NULL};

    enum { ADD, DELETE, GENERATE, INFO };

    App *app = (App *)cd;
    Tcl_HashEntry *e;
    Pat virt[MAX_SEQ], seq[MAX_SEQ];
    Tcl_Obj *list;
    int k, n, i, isNew;

    if (objc < 2) {
        Tcl_WrongNumArgs(interp, 1, objv, "option ?arg?");
        return TCL_ERROR;
    }
    if (Tcl_GetIndexFromObj(interp, objv[1], subs, "option", 0, &k) != TCL_OK) {
        return TCL_ERROR;
    }
    if (k == GENERATE) {
        return Generate(app, interp, objc, objv);
    }
    if (k == INFO && objc == 2) {
        Tcl_HashSearch s;
        list = Tcl_NewListObj(0, NULL);
        for (e = Tcl_FirstHashEntry(&app->virtuals, &s); e; e = Tcl_NextHashEntry(&s)) {
            Tcl_ListObjAppendElement(NULL, list, Tcl_ObjPrintf("<<%s>>", (char *)Tcl_GetHashKey(&app->virtuals, e)));
        }
        Tcl_SetObjResult(interp, list);
        return TCL_OK;
    }
    if (objc < 3 || (k == ADD && objc < 4)) {
        Tcl_WrongNumArgs(interp, 2, objv, "virtual ?sequence ...?");
        return TCL_ERROR;
    }
    if (ParseSeq(interp, Tcl_GetString(objv[2]), virt, &n) != TCL_OK) {
        return TCL_ERROR;
    }
    if (virt[0].type != EV_VIRTUAL) {
        Tcl_SetObjResult(interp, Tcl_ObjPrintf("virtual event \"%s\" is badly formed", Tcl_GetString(objv[2])));
        return TCL_ERROR;
    }
    e = Tcl_FindHashEntry(&app->virtuals, virt[0].name);
    if (k == INFO) {
        if (e) {
            Tcl_SetObjResult(interp, (Tcl_Obj *)Tcl_GetHashValue(e));
        }
        return TCL_OK;
    }
    list = e ? Tcl_DuplicateObj((Tcl_Obj *)Tcl_GetHashValue(e)) : Tcl_NewListObj(0, NULL);
    Tcl_IncrRefCount(list);
    for (i = 3; i < objc; i++) {
        Tcl_Obj *canon;
        Tcl_Size len, j;
        Tcl_Obj *el;
        if (ParseSeq(interp, Tcl_GetString(objv[i]), seq, &n) != TCL_OK || seq[0].type == EV_VIRTUAL) {
            if (seq[0].type == EV_VIRTUAL) {
                Tcl_SetObjResult(
                    interp, Tcl_NewStringObj("virtual event not allowed in definition of another virtual event", -1));
            }
            Tcl_DecrRefCount(list);
            return TCL_ERROR;
        }
        canon = FormatSeq(seq, n);
        Tcl_IncrRefCount(canon);
        Tcl_ListObjLength(NULL, list, &len);
        for (j = 0; j < len; j++) {
            Tcl_ListObjIndex(NULL, list, j, &el);
            if (strcmp(Tcl_GetString(el), Tcl_GetString(canon)) == 0) {
                break;
            }
        }
        if (k == ADD && j == len) {
            Tcl_ListObjAppendElement(NULL, list, canon);
        }
        if (k == DELETE && j < len) {
            Tcl_ListObjReplace(NULL, list, j, 1, 0, NULL);
        }
        Tcl_DecrRefCount(canon);
    }
    {
        Tcl_Size len;
        Tcl_ListObjLength(NULL, list, &len);
        if (e) {
            Tcl_DecrRefCount((Tcl_Obj *)Tcl_GetHashValue(e));
        }
        if (len == 0 || (k == DELETE && objc == 3)) {
            if (e) {
                Tcl_DeleteHashEntry(e);
            }
            Tcl_DecrRefCount(list);
            return TCL_OK;
        }
        if (!e) {
            e = Tcl_CreateHashEntry(&app->virtuals, virt[0].name, &isNew);
        }
        Tcl_SetHashValue(e, list);
    }
    return TCL_OK;
}

/* ------------------------------------------------ ウィジェット内のタグの束縛 */

/* ほかのタグと衝突しない名前で、共通の表に入れる。 */
static Tcl_Obj *PartKey(const Win *w, const char *tag)
{
    Tcl_Obj *k = Tcl_ObjPrintf("\001%s\001%s", w->path, tag);
    Tcl_IncrRefCount(k);
    return k;
}

int TuiBind_EventType(Tcl_Interp *interp, const char *sequence, EvType *type)
{
    Pat seq[MAX_SEQ];
    int n;
    if (ParseSeq(interp, sequence, seq, &n) != TCL_OK) {
        return TCL_ERROR;
    }
    *type = seq[n - 1].type;
    return TCL_OK;
}

/* objvは「?イベント? ?スクリプト?」。 */
int TuiBind_PartCmd(Tcl_Interp *interp, Win *w, const char *tag, int objc, Tcl_Obj *const objv[])
{
    Tcl_Obj *args[4];
    int i, code;
    args[1] = PartKey(w, tag);
    args[0] = args[1];
    for (i = 0; i < objc && i < 2; i++) {
        args[i + 2] = objv[i];
    }
    code = TuiBind_Cmd(w->app, interp, i + 2, args);
    Tcl_DecrRefCount(args[1]);
    return code;
}

void TuiBind_FireParts(Win *w, Ev *ev, Tcl_Obj *tags, Tcl_Obj *except)
{
    Tcl_Size n, m = 0, i, j;
    Tcl_Obj **v, **x = NULL, *keys = Tcl_NewListObj(0, NULL);
    Tcl_IncrRefCount(keys);
    Tcl_ListObjGetElements(NULL, tags, &n, &v);
    if (except) {
        Tcl_ListObjGetElements(NULL, except, &m, &x);
    }
    for (i = 0; i < n; i++) {
        for (j = 0; j < m && strcmp(Tcl_GetString(v[i]), Tcl_GetString(x[j])) != 0; j++) {
        }
        if (j == m) {
            Tcl_Obj *k = PartKey(w, Tcl_GetString(v[i]));
            Tcl_ListObjAppendElement(NULL, keys, k);
            Tcl_DecrRefCount(k);
        }
    }
    Tcl_ListObjLength(NULL, keys, &n);
    if (n && !(w->flags & WF_DEAD)) {
        TuiBind_Fire(w, ev, keys);
    }
    Tcl_DecrRefCount(keys);
}

void TuiBind_DeletePart(Win *w, const char *tag)
{
    Tcl_Obj *k = PartKey(w, tag);
    TuiBind_DeleteTag(w->app, Tcl_GetString(k));
    Tcl_DecrRefCount(k);
}
