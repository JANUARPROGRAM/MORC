#define _XOPEN_SOURCE 700
#include "morc/imports.h"
#include "morc/limits.h"
#include "morc/lexer.h"
#include "morc/parser.h"
#include "morc/util.h"
#include <limits.h>
#include <stdlib.h>
#include <string.h>

#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

/* realpath portabel: di Windows memakai _fullpath dan memastikan berkas ada; separator dinormalkan ke '/'. */
static char *portable_realpath(const char *p, char *out) {
#ifdef _WIN32
    if (!_fullpath(out, p, PATH_MAX)) return NULL;
    FILE *f = fopen(out, "rb");
    if (!f) return NULL;
    fclose(f);
    for (char *q = out; *q; q++) if (*q == '\\') *q = '/';
    return out;
#else
    return realpath(p, out);
#endif
}

static int is_sep(char c) { return c == '/' || c == '\\'; }
static int is_abs_path(const char *p) { return is_sep(p[0]) || (p[0] && p[1] == ':'); }

#define MAX_MODULES 256
#define MAX_DEPTH 32

typedef struct Mod Mod;
typedef struct { const char *alias; Mod *mod; } Alias;
struct Mod {
    char *real;
    char *prefix; /* "" untuk berkas utama */
    Node *prog;
    int file, state; /* state: 1 = sedang dimuat, 2 = selesai */
    Alias *aliases;
    size_t nalias, calias;
};

typedef struct { const char **v; size_t n, cap; } Names;

typedef struct {
    MorcDiagList *dl;
    MorcArena *ar;
    Mod **mods;
    size_t nmods;
    Mod **order; /* post-order, tidak termasuk berkas utama */
    size_t norder;
    size_t total_bytes, total_limit, file_limit;
    int errors;
} L;

static void err(L *l, const Node *at, const char *code, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    l->dl->cur = at->file;
    diag_addv(l->dl, code, MORC_ERROR, at->line, at->col, 1, NULL, fmt, ap);
    va_end(ap);
    l->errors++;
}

/* ---------- himpunan nama ---------- */

static int names_has(const Names *s, const char *n) {
    for (size_t i = 0; i < s->n; i++) if (!strcmp(s->v[i], n)) return 1;
    return 0;
}
static void names_add(Names *s, const char *n) {
    if (names_has(s, n)) return;
    if (s->n == s->cap) {
        s->cap = s->cap ? s->cap * 2 : 8;
        s->v = morc_xrealloc_array(s->v, s->cap, sizeof *s->v);
    }
    s->v[s->n++] = n;
}
static void names_free(Names *s) { free(s->v); memset(s, 0, sizeof *s); }

/* ---------- penulisan ulang nama ---------- */

typedef struct {
    L *l;
    Mod *m;
    Names funcs, structs, enums, gfull, gdecl;
    Names *scopes;
    size_t nscopes, cscopes;
    int in_func;
} Rn;

static const char *mangle_with(Rn *r, const char *prefix, const char *name) {
    if (!prefix[0]) return name;
    size_t a = strlen(prefix), b = strlen(name);
    char *q = arena_alloc(r->l->ar, a + b + 2);
    memcpy(q, prefix, a);
    q[a] = '.';
    memcpy(q + a + 1, name, b + 1);
    return q;
}
static const char *mangle(Rn *r, const char *name) { return mangle_with(r, r->m->prefix, name); }

static void push_scope(Rn *r) {
    if (r->nscopes == r->cscopes) {
        r->cscopes = r->cscopes ? r->cscopes * 2 : 8;
        r->scopes = morc_xrealloc_array(r->scopes, r->cscopes, sizeof *r->scopes);
    }
    memset(&r->scopes[r->nscopes++], 0, sizeof(Names));
}
static void pop_scope(Rn *r) { names_free(&r->scopes[--r->nscopes]); }
static int is_local(Rn *r, const char *n) {
    for (size_t i = 0; i < r->nscopes; i++) if (names_has(&r->scopes[i], n)) return 1;
    return 0;
}
static void declare_local(Rn *r, const char *n) { if (r->nscopes) names_add(&r->scopes[r->nscopes - 1], n); }
static const Names *visible_globals(Rn *r) { return r->in_func ? &r->gfull : &r->gdecl; }
static int is_global(Rn *r, const char *n) { return names_has(visible_globals(r), n); }
static int at_depth0(Rn *r) { return !r->in_func && r->nscopes == 0; }

static Mod *find_alias(Rn *r, const char *alias) {
    for (size_t i = 0; i < r->m->nalias; i++) if (!strcmp(r->m->aliases[i].alias, alias)) return r->m->aliases[i].mod;
    return NULL;
}

static const char *qualified(Rn *r, const Node *at, Mod *target, const char *member) {
    if (member[0] == '_') err(r->l, at, "MORC-S010", "'%s' bersifat privat di modul '%s' dan tidak dapat diakses dari luar", member, target->prefix);
    return mangle_with(r, target->prefix, member);
}

static void walk(Rn *r, Node *n);

static void walk_kids(Rn *r, Node *n) {
    walk(r, n->a);
    walk(r, n->b);
    walk(r, n->c);
    for (size_t i = 0; i < n->kids.n; i++) walk(r, n->kids.v[i]);
}

static void rename_type(Rn *r, Node *t) {
    const char *dot = strchr(t->text, '.');
    if (dot) {
        char alias[128];
        size_t la = (size_t)(dot - t->text);
        if (la < sizeof alias) {
            memcpy(alias, t->text, la);
            alias[la] = '\0';
            Mod *m = find_alias(r, alias);
            if (m) t->text = qualified(r, t, m, dot + 1);
            else err(r->l, t, "MORC-S001", "alias modul '%s' tidak terdefinisi", alias);
        }
    } else if (names_has(&r->structs, t->text) || names_has(&r->enums, t->text)) {
        t->text = mangle(r, t->text);
    }
}

static void declare_target(Rn *r, Node *id) { /* deklarasi variabel baru di lingkup saat ini */
    if (at_depth0(r)) {
        names_add(&r->gdecl, id->text);
        id->text = mangle(r, id->text);
    } else {
        declare_local(r, id->text);
    }
}

/* pola: nama pengikat -> variabel lokal; Enum.Varian / alias.Enum.Varian -> nama enum diberi awalan modul */
static void walk_pattern(Rn *r, Node *pat) {
    if (pat->kind != N_PATTERN) { walk(r, pat); return; }
    const char *dot = strrchr(pat->text, '.');
    if (!dot) {
        if (strcmp(pat->text, "_")) declare_local(r, pat->text);
    } else {
        size_t hl = (size_t)(dot - pat->text);
        char head[256];
        if (hl < sizeof head) {
            memcpy(head, pat->text, hl);
            head[hl] = '\0';
            const char *variant = dot + 1, *newhead = head;
            char *inner = strchr(head, '.');
            if (inner) { /* alias.Enum */
                *inner = '\0';
                Mod *m = find_alias(r, head);
                if (m) newhead = qualified(r, pat, m, inner + 1);
                else err(r->l, pat, "MORC-S001", "alias modul '%s' tidak terdefinisi", head);
            } else if (names_has(&r->enums, head)) {
                newhead = mangle(r, head);
            }
            size_t a = strlen(newhead), b = strlen(variant);
            char *q = arena_alloc(r->l->ar, a + b + 2);
            memcpy(q, newhead, a);
            q[a] = '.';
            memcpy(q + a + 1, variant, b + 1);
            pat->text = q;
        }
    }
    for (size_t i = 0; i < pat->kids.n; i++) walk_pattern(r, pat->kids.v[i]);
}

static void walk(Rn *r, Node *n) {
    if (!n) return;
    switch (n->kind) {
    case N_IMPORT: case N_SECURITY: case N_ALLOW: case N_DENY: case N_TRAIT: case N_IMPL:
    case N_INT: case N_FLOAT: case N_BOOL: case N_NULLLIT: case N_STRLIT:
        return;
    case N_SQL:
        if (!is_local(r, n->text) && is_global(r, n->text)) n->text = mangle(r, n->text);
        for (size_t i = 0; i < n->kids.n; i++) walk(r, n->kids.v[i]);
        return;
    case N_TRANSACTION:
        if (!is_local(r, n->text) && is_global(r, n->text)) n->text = mangle(r, n->text);
        walk(r, n->b);
        return;
    case N_DATABASE:
        walk(r, n->a);
        names_add(&r->gdecl, n->text);
        n->text = mangle(r, n->text);
        return;
    case N_TYPE:
        rename_type(r, n);
        walk(r, n->a);
        for (size_t i = 0; i < n->kids.n; i++) walk(r, n->kids.v[i]);
        return;
    case N_IDENT:
        if (!is_local(r, n->text) && is_global(r, n->text)) n->text = mangle(r, n->text);
        else if (!is_local(r, n->text) && names_has(&r->enums, n->text)) n->text = mangle(r, n->text);
        return;
    case N_MEMBER:
        if (n->a && n->a->kind == N_IDENT && !is_local(r, n->a->text) && !is_global(r, n->a->text)) {
            Mod *m = find_alias(r, n->a->text);
            if (m) {
                n->kind = N_IDENT;
                n->text = qualified(r, n, m, n->text);
                n->a = NULL;
                return;
            }
        }
        walk(r, n->a);
        return;
    case N_CALL: {
        Node *c = n->a;
        if (c && c->kind == N_IDENT && (names_has(&r->funcs, c->text) || names_has(&r->structs, c->text))) c->text = mangle(r, c->text);
        else walk(r, c);
        for (size_t i = 0; i < n->kids.n; i++) walk(r, n->kids.v[i]);
        return;
    }
    case N_BLOCK:
        push_scope(r);
        for (size_t i = 0; i < n->kids.n; i++) walk(r, n->kids.v[i]);
        pop_scope(r);
        return;
    case N_FOR:
        walk(r, n->a);
        push_scope(r);
        declare_local(r, n->text);
        walk(r, n->b);
        pop_scope(r);
        return;
    case N_MATCH:
        walk(r, n->a);
        for (size_t i = 0; i < n->kids.n; i++) {
            Node *arm = n->kids.v[i];
            push_scope(r);
            walk_pattern(r, arm->a);
            walk(r, arm->b);
            pop_scope(r);
        }
        return;
    case N_ASSIGN: {
        walk(r, n->c);
        walk(r, n->b);
        Node *t = n->a;
        if (t->kind != N_IDENT) { walk(r, t); return; }
        int declares = !n->c || n->b || (n->flags & F_CONST);
        if (!declares) {
            if (is_local(r, t->text)) return;
            if (is_global(r, t->text)) { t->text = mangle(r, t->text); return; }
        }
        declare_target(r, t);
        return;
    }
    case N_STATE: case N_COMPUTED:
        walk(r, n->a);
        walk(r, n->b);
        names_add(&r->gdecl, n->text);
        n->text = mangle(r, n->text);
        return;
    case N_FUNC: {
        n->text = mangle(r, n->text);
        r->in_func = 1;
        push_scope(r);
        for (size_t i = 0; i < n->kids.n; i++) {
            declare_local(r, n->kids.v[i]->text);
            walk(r, n->kids.v[i]->a);
        }
        walk(r, n->a);
        walk(r, n->b);
        pop_scope(r);
        r->in_func = 0;
        return;
    }
    case N_ENUM:
        n->text = mangle(r, n->text);
        for (size_t i = 0; i < n->kids.n; i++)
            for (size_t j = 0; j < n->kids.v[i]->kids.n; j++) walk(r, n->kids.v[i]->kids.v[j]);
        return;
    case N_STRUCT:
        n->text = mangle(r, n->text);
        for (size_t i = 0; i < n->kids.n; i++) walk(r, n->kids.v[i]->a);
        return;
    default:
        walk_kids(r, n);
    }
}

static void rename_module(L *l, Mod *m) {
    Rn r;
    memset(&r, 0, sizeof r);
    r.l = l;
    r.m = m;
    Node *prog = m->prog;
    for (size_t i = 0; i < prog->kids.n; i++) {
        const Node *k = prog->kids.v[i];
        if (k->kind == N_FUNC) { names_add(&r.funcs, k->text); names_add(&r.gfull, k->text); }
        else if (k->kind == N_STRUCT) names_add(&r.structs, k->text);
        else if (k->kind == N_ENUM) names_add(&r.enums, k->text);
        else if (k->kind == N_STATE || k->kind == N_COMPUTED || k->kind == N_DATABASE) names_add(&r.gfull, k->text);
        else if (k->kind == N_ASSIGN && k->a->kind == N_IDENT) names_add(&r.gfull, k->a->text);
    }
    /* nama fungsi/struct yang dideklarasikan, tetapi rujukan sebelum deklarasi variabel tetap sah (hoisting) */
    for (size_t i = 0; i < prog->kids.n; i++) {
        Node *k = prog->kids.v[i];
        if (k->kind == N_IMPORT || k->kind == N_SECURITY || k->kind == N_ALLOW || k->kind == N_DENY) continue;
        walk(&r, k);
    }
    names_free(&r.funcs);
    names_free(&r.structs);
    names_free(&r.enums);
    names_free(&r.gfull);
    names_free(&r.gdecl);
    for (size_t i = 0; i < r.nscopes; i++) names_free(&r.scopes[i]);
    free(r.scopes);
}

/* ---------- pemuatan berkas ---------- */

static char *dir_of(const char *path) {
    const char *s = NULL;
    for (const char *q = path; *q; q++) if (is_sep(*q)) s = q;
    if (!s) return morc_xstrdup(".");
    if (s == path) return morc_xstrdup("/");
    return morc_xstrndup(path, (size_t)(s - path));
}

static int has_suffix(const char *s, const char *suf) {
    size_t a = strlen(s), b = strlen(suf);
    return a >= b && !strcmp(s + a - b, suf);
}

static char *sanitize_stem(const char *path) {
    const char *b = path;
    for (const char *q = path; *q; q++) if (is_sep(*q)) b = q + 1;
    size_t n = strlen(b);
    if (has_suffix(b, ".morc")) n -= 5;
    char *s = morc_xmalloc(n + 2);
    size_t j = 0;
    if (n && b[0] >= '0' && b[0] <= '9') s[j++] = '_';
    for (size_t i = 0; i < n; i++) {
        char c = b[i];
        s[j++] = ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_') ? c : '_';
    }
    if (j == 0) s[j++] = 'm';
    s[j] = '\0';
    return s;
}

static int process(L *l, Mod *m, const char *dir, int depth);

static Mod *load_new(L *l, const Node *imp, const char *shown, const char *real, int depth) {
    size_t len = 0;
    int rerr = 0;
    char *raw = (char *)morc_read_file_limited(shown, l->file_limit, &len, &rerr);
    if (!raw) {
        if (rerr == 2) err(l, imp, "MORC-S012", "modul '%s' melebihi batas ukuran %zu byte (MORC_MAX_SOURCE)", shown, l->file_limit);
        else if (rerr == 3) err(l, imp, "MORC-S012", "kehabisan memori saat membaca modul '%s'", shown);
        else err(l, imp, "MORC-S012", "modul '%s' tidak dapat dibuka", shown);
        return NULL;
    }
    if (len > l->total_limit - l->total_bytes) {
        free(raw);
        err(l, imp, "MORC-S012", "total ukuran modul yang diimpor melebihi batas %zu byte (MORC_MAX_IMPORT_TOTAL)", l->total_limit);
        return NULL;
    }
    l->total_bytes += len;
    const char *body = raw;
    if (len >= 3 && (unsigned char)raw[0] == 0xEF && (unsigned char)raw[1] == 0xBB && (unsigned char)raw[2] == 0xBF) { body += 3; len -= 3; }
    Mod *m = morc_xmalloc(sizeof *m);
    memset(m, 0, sizeof *m);
    m->real = morc_xstrdup(real);
    m->state = 1;
    m->file = diag_add_file(l->dl, shown, body, len);

    char *stem = sanitize_stem(shown);
    char *prefix = stem;
    for (int k = 2;; k++) { /* awalan harus unik */
        int clash = 0;
        for (size_t i = 0; i < l->nmods; i++) if (!strcmp(l->mods[i]->prefix, prefix)) clash = 1;
        if (!clash && prefix[0]) break;
        char buf[160];
        snprintf(buf, sizeof buf, "%s_%d", stem, k);
        if (prefix != stem) free(prefix);
        prefix = morc_xstrdup(buf);
    }
    m->prefix = prefix;
    if (prefix != stem) free(stem);
    l->mods[l->nmods++] = m;

    int saved = l->dl->cur;
    l->dl->cur = m->file;
    TokenVec tv;
    memset(&tv, 0, sizeof tv);
    int before = diag_error_count(l->dl);
    lex_source(body, len, l->dl, &tv);
    Node *prog = NULL;
    if (diag_error_count(l->dl) == before) prog = parse_program(&tv, l->dl, l->ar);
    tokens_free(&tv);
    l->dl->cur = saved;
    free(raw);
    if (!prog) { l->errors++; return NULL; }
    m->prog = prog;
    char *d = dir_of(shown);
    int ok = process(l, m, d, depth + 1);
    free(d);
    m->state = 2;
    if (!ok) return NULL;
    if (l->norder < MAX_MODULES) l->order[l->norder++] = m;
    return m;
}

static int process(L *l, Mod *m, const char *dir, int depth) {
    int ok = 1;
    if (depth > MAX_DEPTH) { err(l, m->prog, "MORC-S012", "import terlalu dalam (maks %d)", MAX_DEPTH); return 0; }
    for (size_t i = 0; i < m->prog->kids.n; i++) {
        Node *k = m->prog->kids.v[i];
        if (m->prefix[0] && (k->kind == N_SECURITY || k->kind == N_ALLOW || k->kind == N_DENY)) {
            err(l, k, "MORC-S013", "direktif keamanan hanya boleh berada di berkas utama, bukan di modul yang diimpor");
            ok = 0;
            continue;
        }
        if (k->kind != N_IMPORT) continue;
        const Node *ps = k->a;
        if (ps->kids.n != 0) { err(l, k, "MORC-S012", "path import harus string literal tanpa interpolasi"); ok = 0; continue; }
        char shown[PATH_MAX];
        const char *p = ps->text;
        if (is_abs_path(p)) snprintf(shown, sizeof shown, "%s", p);
        else if (!strcmp(dir, ".")) snprintf(shown, sizeof shown, "%s", p);
        else snprintf(shown, sizeof shown, "%s/%s", dir, p);
        if (!has_suffix(shown, ".morc")) strncat(shown, ".morc", sizeof shown - strlen(shown) - 1);
        char real[PATH_MAX];
        if (!portable_realpath(shown, real)) { err(l, k, "MORC-S012", "modul '%s' tidak ditemukan", shown); ok = 0; continue; }
        if (!has_suffix(real, ".morc")) { /* symlink ke berkas lain (mis. /dev/zero) tidak boleh dibaca sebagai modul */
            err(l, k, "MORC-S012", "modul '%s' menunjuk ke '%s', bukan berkas .morc", shown, real);
            ok = 0;
            continue;
        }
        Mod *dep = NULL;
        for (size_t j = 0; j < l->nmods; j++) if (!strcmp(l->mods[j]->real, real)) dep = l->mods[j];
        if (dep) {
            if (dep->state == 1) { err(l, k, "MORC-S011", "import melingkar: '%s' sudah sedang dimuat", shown); ok = 0; continue; }
        } else {
            if (l->nmods >= MAX_MODULES) { err(l, k, "MORC-S012", "terlalu banyak modul (maks %d)", MAX_MODULES); ok = 0; continue; }
            dep = load_new(l, k, shown, real, depth);
            if (!dep) { ok = 0; continue; }
        }
        char *alias = k->text ? (char *)k->text : sanitize_stem(shown);
        int dup = 0;
        for (size_t j = 0; j < m->nalias; j++) if (!strcmp(m->aliases[j].alias, alias)) dup = 1;
        if (dup) { err(l, k, "MORC-S012", "alias '%s' dipakai lebih dari sekali", alias); ok = 0; continue; }
        if (m->nalias == m->calias) {
            m->calias = m->calias ? m->calias * 2 : 4;
            m->aliases = morc_xrealloc_array(m->aliases, m->calias, sizeof *m->aliases);
        }
        m->aliases[m->nalias].alias = k->text ? k->text : arena_strdup(l->ar, alias);
        m->aliases[m->nalias++].mod = dep;
        if (!k->text) free(alias);
    }
    if (ok) rename_module(l, m);
    return ok;
}

Node *resolve_imports(Node *main_prog, const char *main_path, MorcDiagList *dl, MorcArena *ar) {
    int has_import = 0;
    for (size_t i = 0; i < main_prog->kids.n; i++) if (main_prog->kids.v[i]->kind == N_IMPORT) has_import = 1;
    if (!has_import) return main_prog;

    L l;
    memset(&l, 0, sizeof l);
    l.dl = dl;
    l.ar = ar;
    l.total_limit = morc_env_limit("MORC_MAX_IMPORT_TOTAL", MORC_DEFAULT_MAX_IMPORT_TOTAL);
    l.file_limit = morc_env_limit("MORC_MAX_SOURCE", MORC_DEFAULT_MAX_SOURCE);
    l.mods = morc_xmalloc((MAX_MODULES + 1) * sizeof *l.mods);
    l.order = morc_xmalloc((MAX_MODULES + 1) * sizeof *l.order);

    Mod *mainm = morc_xmalloc(sizeof *mainm);
    memset(mainm, 0, sizeof *mainm);
    mainm->real = morc_xstrdup(main_path);
    char rp[PATH_MAX];
    if (portable_realpath(main_path, rp)) { free(mainm->real); mainm->real = morc_xstrdup(rp); }
    mainm->prefix = morc_xstrdup("");
    mainm->prog = main_prog;
    mainm->state = 1;
    l.mods[l.nmods++] = mainm;

    char *dir = dir_of(main_path);
    int ok = process(&l, mainm, dir, 0);
    free(dir);

    Node *merged = NULL;
    if (ok && !l.errors) {
        merged = arena_alloc(ar, sizeof *merged);
        merged->kind = N_PROGRAM;
        merged->line = merged->col = 1;
        for (size_t i = 0; i < main_prog->kids.n; i++) {
            Node *k = main_prog->kids.v[i];
            if (k->kind == N_SECURITY || k->kind == N_ALLOW || k->kind == N_DENY) nodevec_push(ar, &merged->kids, k);
        }
        for (size_t mi = 0; mi < l.norder; mi++) {
            Node *p = l.order[mi]->prog;
            for (size_t i = 0; i < p->kids.n; i++) if (p->kids.v[i]->kind != N_IMPORT) nodevec_push(ar, &merged->kids, p->kids.v[i]);
        }
        for (size_t i = 0; i < main_prog->kids.n; i++) {
            Node *k = main_prog->kids.v[i];
            if (k->kind == N_IMPORT || k->kind == N_SECURITY || k->kind == N_ALLOW || k->kind == N_DENY) continue;
            nodevec_push(ar, &merged->kids, k);
        }
    }
    for (size_t i = 0; i < l.nmods; i++) {
        free(l.mods[i]->real);
        free(l.mods[i]->prefix);
        free(l.mods[i]->aliases);
        free(l.mods[i]);
    }
    free(l.mods);
    free(l.order);
    return merged;
}
