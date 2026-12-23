/*
 * tuitk_optdb.c -- オプションデータベース(optionコマンド)
 *
 * 項目は追加した順に並べる。照合は優先度の高いもの、同じなら後から追加したものを選ぶ。
 * Tkと同じく、指定の細かさ(名前かクラスか、*の有無)は選び方に関係しない。
 */
#include <ctype.h>
#include <stdlib.h>
#include <string.h>
#include "tuitk_int.h"

/* パターンの1区切り。wildは、前に*が付いている(間に何階層あってもよい)ことを表す。 */
typedef struct Part {
    const char *name;
    int wild;
} Part;

typedef struct Entry {
    char *pattern, *value;
    char *names;              /* partsが指す文字列 */
    Part *parts;
    int n, priority;
} Entry;

struct OptDb {
    Entry *v;
    int n, cap;
};

/* 照合する相手。根から順に並べた、ウィジェットの名前とクラス。 */
typedef struct Path {
    const char **names, **classes;
    int n;
} Path;

static char *Dup(const char *s)
{
    size_t n = strlen(s) + 1;
    return (char *)memcpy(ckalloc((unsigned)n), s, n);
}

static void FreeEntry(Entry *e)
{
    ckfree(e->pattern);
    ckfree(e->value);
    ckfree(e->names);
    ckfree((char *)e->parts);
}

void TuiOptDb_Clear(App *app)
{
    struct OptDb *db = app->optDb;
    int i;
    if (!db) {
        return;
    }
    for (i = 0; i < db->n; i++) {
        FreeEntry(&db->v[i]);
    }
    if (db->v) {
        ckfree((char *)db->v);
    }
    ckfree((char *)db);
    app->optDb = NULL;
}

/* "*Frame.b*text"を区切りに分ける。 */
static void Split(Entry *e)
{
    char *p;
    int n = 1, wild;
    for (p = e->pattern; *p; p++) {
        if (*p == '.' || *p == '*') {
            n++;
        }
    }
    e->parts = (Part *)ckalloc(sizeof(Part) * (unsigned)n);
    e->names = p = Dup(e->pattern);
    wild = *p == '*';
    if (wild) {
        p++;
    }
    for (e->n = 0;;) {
        Part *t = &e->parts[e->n++];
        t->wild = wild;
        t->name = p;
        while (*p && *p != '.' && *p != '*') {
            p++;
        }
        if (!*p) {
            return;
        }
        wild = *p == '*' || p[1] == '*';      /* "a.*b"は"a*b"と同じ */
        if (*p == '.' && wild) {
            *p++ = '\0';
        }
        *p++ = '\0';
    }
}

static void Add(App *app, const char *pattern, const char *value, int priority)
{
    struct OptDb *db = app->optDb;
    Entry *e;
    int i;
    if (!db) {
        db = app->optDb = (struct OptDb *)ckalloc(sizeof *db);
        memset(db, 0, sizeof *db);
    }
    for (i = 0; i < db->n; i++) {
        if (strcmp(db->v[i].pattern, pattern) != 0) {
            continue;
        }
        if (db->v[i].priority > priority) {
            return;   /* 同じ相手に当てはまり、必ず負ける */
        }
        FreeEntry(&db->v[i]);
        memmove(db->v + i, db->v + i + 1, sizeof(Entry) * (size_t)(db->n - i - 1));
        db->n--;
        break;
    }
    if (db->n == db->cap) {
        db->cap = db->cap ? db->cap * 2 : 16;
        db->v = (Entry *)ckrealloc((char *)db->v, sizeof(Entry) * (unsigned)db->cap);
    }
    e = &db->v[db->n++];
    e->pattern = Dup(pattern);
    e->value = Dup(value);
    e->priority = priority;
    Split(e);
}

static int Same(const char *want, const char *name, const char *cls)
{
    return *want && (strcmp(want, name) == 0 || strcmp(want, cls) == 0);
}

/* 最後の区切り(オプション)を除いた部分が、ウィジェットに当てはまるか。 */
static int MatchPath(const Entry *e, int j, const Path *p, int i)
{
    if (j == e->n - 1) {
        return e->parts[j].wild || i == p->n;
    }
    for (; i < p->n; i++) {
        if (Same(e->parts[j].name, p->names[i], p->classes[i]) && MatchPath(e, j + 1, p, i + 1)) {
            return 1;
        }
        if (!e->parts[j].wild) {
            return 0;
        }
    }
    return 0;
}

static void GetPath(Win *w, const char *cls, Path *p)
{
    Win *a;
    int i;
    for (p->n = 0, a = w; a; a = a->parent) {
        p->n++;
    }
    p->names = (const char **)ckalloc(sizeof(char *) * 2 * (unsigned)p->n);
    p->classes = p->names + p->n;
    for (i = p->n - 1, a = w; a; a = a->parent, i--) {
        p->names[i] = a->parent ? a->name : w->app->appName;
        p->classes[i] = a == w && cls ? cls : a->className;
    }
}

const char *TuiOptDb_Get(Win *w, const char *name, const char *optClass, const char *cls)
{
    const struct OptDb *db = w->app->optDb;
    const Entry *best = NULL;
    Path p;
    int i;
    if (!db) {
        return NULL;
    }
    GetPath(w, cls, &p);
    for (i = 0; i < db->n; i++) {
        const Entry *e = &db->v[i];
        if ((!best || e->priority >= best->priority) && Same(e->parts[e->n - 1].name, name, optClass) &&
            MatchPath(e, 0, &p, 0)) {
            best = e;
        }
    }
    ckfree((char *)p.names);
    return best ? best->value : NULL;
}

const char **TuiOptDb_Values(Win *w, const OptSpec *specs)
{
    const struct OptDb *db = w->app->optDb;
    const Entry **best;
    Path p;
    int i, k, n = 0;
    if (!db || !db->n) {
        return NULL;
    }
    while (specs[n].name) {
        n++;
    }
    best = (const Entry **)ckalloc(sizeof *best * (unsigned)(n + 1));
    memset((char *)best, 0, sizeof *best * (size_t)(n + 1));
    GetPath(w, NULL, &p);
    for (i = 0; i < db->n; i++) {
        const Entry *e = &db->v[i];
        const char *leaf = e->parts[e->n - 1].name;
        if (!MatchPath(e, 0, &p, 0)) {
            continue;
        }
        for (k = 0; k < n; k++) {
            if (specs[k].type != OPT_SYNONYM && (!best[k] || e->priority >= best[k]->priority) &&
                Same(leaf, specs[k].dbName, specs[k].dbClass)) {
                best[k] = e;
            }
        }
    }
    ckfree((char *)p.names);
    for (k = 0; k < n; k++) {
        ((const char **)best)[k] = best[k] ? best[k]->value : NULL;
    }
    return (const char **)best;
}

/* ------------------------------------------------------------ コマンド */

static int GetPriority(Tcl_Interp *interp, Tcl_Obj *o, int *out)
{
    static const struct {
        const char *name;
        int value;
    } levels[] = {{"widgetDefault", 20}, {"startupFile", 40}, {"userDefault", 60}, {"interactive", 80}};

    const char *s = Tcl_GetString(o);
    char *end;
    int i;
    unsigned long v;
    for (i = 0; i < 4; i++) {
        if (*s && strncmp(s, levels[i].name, strlen(s)) == 0) {
            *out = levels[i].value;
            return TCL_OK;
        }
    }
    v = strtoul(s, &end, 0);
    if (end != s && !*end && *s != '-' && v <= 100) {
        *out = (int)v;
        return TCL_OK;
    }
    Tcl_SetObjResult(
        interp, Tcl_ObjPrintf("bad priority level \"%s\": must be "
                              "widgetDefault, startupFile, userDefault, interactive, or a number between 0 and 100",
                              s));
    return TCL_ERROR;
}

static int Blank(char c)
{
    return c == ' ' || c == '\t';
}

/* リソースファイルの内容を読む。sは書き換える。 */
static int Parse(Tcl_Interp *interp, App *app, char *s, int priority)
{
    const char *what = "colon";
    int line = 1;
    char *d, *name, *value;
#define CONTINUES(p) ((p)[0] == '\\' && (p)[1] == '\n')     /* 次の行へ続く */
    for (;;) {
        while (Blank(*s)) {
            s++;
        }
        if (*s == '#' || *s == '!') {
            while (*s && *s != '\n') {
                if (CONTINUES(s)) {
                    s++;
                    line++;
                }
                s++;
            }
        }
        if (*s == '\n') {
            s++;
            line++;
            continue;
        }
        if (!*s) {
            return TCL_OK;
        }
        for (name = d = s; *s != ':';) {
            if (!*s || *s == '\n') {
                goto missing;
            }
            if (CONTINUES(s)) {
                s += 2;
                line++;
            } else {
                *d++ = *s++;
            }
        }
        while (d > name && Blank(d[-1])) {
            d--;
        }
        *d = '\0';
        for (s++; Blank(*s); s++) {
        }
        if (*s == '\\' && Blank(s[1])) {
            s++;
        }
        what = "value";
        if (!*s) {
            goto missing;
        }
        what = "newline";
        for (value = d = s; *s != '\n';) {
            if (!*s) {
                goto missing;
            }
            if (CONTINUES(s)) {
                s += 2;
                line++;
                continue;
            }
            if (*s == '\\' && s[1] == 'n') {
                *d++ = '\n';
                s += 2;
                continue;
            }
            if (*s == '\\' && s[1] == '\\') {
                s++;
            } else if (*s == '\\' && s[1] >= '0' && s[1] <= '3' && isdigit((unsigned char)s[2]) &&
                       isdigit((unsigned char)s[3])) {
                /* 文字コードの8進表記。Tkと同じく、2桁目からは8と9も受け付け、下の3ビットだけを使う。 */
                d += TuiUtf_Encode((unsigned)((s[1] & 7) << 6 | (s[2] & 7) << 3 | (s[3] & 7)), d);
                s += 4;
                continue;
            }
            *d++ = *s++;
        }
        s++;
        *d = '\0';
        Add(app, name, value, priority);
        line++;
        what = "colon";
    }
#undef CONTINUES
missing:
    Tcl_SetObjResult(interp, Tcl_ObjPrintf("missing %s on line %d", what, line));
    return TCL_ERROR;
}

static int ReadFile(Tcl_Interp *interp, App *app, Tcl_Obj *file, int priority)
{
    Tcl_Channel ch = Tcl_FSOpenFileChannel(interp, file, "r", 0);
    Tcl_Obj *o;
    char *s;
    int code;
    if (!ch) {
        return TCL_ERROR;
    }
    /* Tkと同じく、OSの文字コードによらずUTF-8で読む。 */
    Tcl_SetChannelOption(NULL, ch, "-encoding", "utf-8");
    o = Tcl_NewObj();
    Tcl_IncrRefCount(o);
    if (Tcl_ReadChars(ch, o, -1, 0) < 0) {
        Tcl_SetObjResult(interp,
                         Tcl_ObjPrintf("error reading file \"%s\": %s", Tcl_GetString(file), Tcl_PosixError(interp)));
        Tcl_Close(NULL, ch);
        Tcl_DecrRefCount(o);
        return TCL_ERROR;
    }
    Tcl_Close(NULL, ch);
    s = Dup(Tcl_GetString(o));
    Tcl_DecrRefCount(o);
    code = Parse(interp, app, s, priority);
    ckfree(s);
    return code;
}

int TuiOption_Cmd(ClientData cd, Tcl_Interp *interp, int objc, Tcl_Obj *const objv[])
{
    static const char *const subs[] = {"add", "clear", "get", "readfile", NULL};

    static const struct {
        int min, max;
        const char *usage;
    } args[] = {
        {4, 5, "pattern value ?priority?"}, {2, 2, ""}, {5, 5, "window name class"}, {3, 4, "fileName ?priority?"}};

    enum { ADD, CLEAR, GET, READFILE };

    App *app = (App *)cd;
    Win *w;
    const char *s;
    int k, priority = 80;

    if (objc < 2) {
        Tcl_WrongNumArgs(interp, 1, objv, "cmd arg ?arg ...?");
        return TCL_ERROR;
    }
    if (!app->root) {
        Tcl_SetObjResult(interp,
                         Tcl_NewStringObj("can't invoke \"option\" command: application has been destroyed", -1));
        return TCL_ERROR;
    }
    if (Tcl_GetIndexFromObj(interp, objv[1], subs, "option", 0, &k) != TCL_OK) {
        return TCL_ERROR;
    }
    if (objc < args[k].min || objc > args[k].max) {
        Tcl_WrongNumArgs(interp, 2, objv, args[k].usage);
        return TCL_ERROR;
    }
    switch (k) {
    case ADD:
        if (objc == 5 && GetPriority(interp, objv[4], &priority) != TCL_OK) {
            return TCL_ERROR;
        }
        Add(app, Tcl_GetString(objv[2]), Tcl_GetString(objv[3]), priority);
        break;
    case CLEAR:
        TuiOptDb_Clear(app);
        break;
    case GET:
        if (!(w = TuiWin_FromObj(interp, app, objv[2]))) {
            return TCL_ERROR;
        }
        s = TuiOptDb_Get(w, Tcl_GetString(objv[3]), Tcl_GetString(objv[4]), NULL);
        if (s) {
            Tcl_SetObjResult(interp, Tcl_NewStringObj(s, -1));
        }
        break;
    case READFILE:
        if (objc == 4 && GetPriority(interp, objv[3], &priority) != TCL_OK) {
            return TCL_ERROR;
        }
        return ReadFile(interp, app, objv[2], priority);
    }
    return TCL_OK;
}
