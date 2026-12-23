#include "morc/interp.h"
#include "morc/limits.h"
#include "morc/rt.h"
#include "morc/util.h"
#include <errno.h>
#include <limits.h>
#include <math.h>
#include <setjmp.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define MAX_DEPTH 1000


typedef struct Var Var;
struct Var {
    const char *name;
    Val *v;
    Node *type;
    Node *expr; /* computed */
    int is_const, moved, optional, computed;
    Var *next;
};
typedef struct Scope Scope;
struct Scope {
    Var *vars;
    Scope *parent;
};

typedef enum { ST_OK = 0, ST_STOP, ST_SKIP, ST_GIVE } Status;


static Val *eval(I *it, Scope *sc, const Node *n);
static Status exec_block(I *it, Scope *parent, const Node *block);
static Status exec_stmt(I *it, Scope *sc, const Node *n);

/* ---------- util ---------- */

_Noreturn void rt_fail(I *it, const Node *n, const char *code, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    it->dl->cur = n->file;
    diag_addv(it->dl, code, MORC_ERROR, n->line, n->col, 1, NULL, fmt, ap);
    va_end(ap);
    longjmp(it->jb, 1);
}

Val *nv(I *it, VT t) {
    Val *v = arena_alloc(it->ar, sizeof *v);
    v->t = t;
    return v;
}
Val *mk_int(I *it, long long x) { Val *v = nv(it, V_INT); v->i = x; return v; }
Val *mk_float(I *it, double x) { Val *v = nv(it, V_FLOAT); v->f = x; return v; }
Val *mk_bool(I *it, int x) { Val *v = nv(it, V_BOOL); v->b = x != 0; return v; }
Val *mk_null(I *it) { return nv(it, V_NULL); }
Val *mk_str(I *it, const char *s, size_t n) {
    Val *v = nv(it, V_STR);
    v->s = arena_alloc(it->ar, n + 1);
    memcpy(v->s, s, n);
    v->n = n;
    return v;
}

void grow(I *it, Val *x) {
    if (x->cnt < x->cap) return;
    size_t nc = x->cap ? x->cap * 2 : 4;
    Val **nvv = arena_alloc(it->ar, nc * sizeof *nvv);
    if (x->cnt) memcpy(nvv, x->v, x->cnt * sizeof *nvv);
    x->v = nvv;
    if (x->t == V_MAP) {
        Val **nk = arena_alloc(it->ar, nc * sizeof *nk);
        if (x->cnt) memcpy(nk, x->keys, x->cnt * sizeof *nk);
        x->keys = nk;
    }
    if (x->t == V_REC) {
        char **nf = arena_alloc(it->ar, nc * sizeof *nf);
        if (x->cnt) memcpy(nf, x->fnames, x->cnt * sizeof *nf);
        x->fnames = nf;
    }
    x->cap = nc;
}
void seq_push(I *it, Val *a, Val *x) { grow(it, a); a->v[a->cnt++] = x; }

const char *tname(const Val *v) {
    switch (v->t) {
    case V_UNSET: return "(belum diisi)";
    case V_NULL: return "null";
    case V_INT: return "Int";
    case V_FLOAT: return "Float";
    case V_BOOL: return "Bool";
    case V_STR: return "String";
    case V_ARR: return "Array";
    case V_TUPLE: return "Tuple";
    case V_REC: return v->sname ? v->sname : "Record";
    case V_MAP: return "Map";
    case V_ENUM: return v->sname ? v->sname : "Enum";
    case V_DB: return "Database";
    }
    return "?";
}

/* ---------- format tampilan ---------- */

void sb_add(SB *b, const char *s, size_t n) {
    if (n > SIZE_MAX / 4 || b->n > SIZE_MAX / 4) { fputs("morc: string terlalu besar\n", stderr); exit(2); }
    if (b->n + n + 1 > b->cap) {
        b->cap = morc_grow_cap(b->cap, b->n + n + 1, 64);
        b->p = morc_xrealloc(b->p, b->cap);
    }
    memcpy(b->p + b->n, s, n);
    b->n += n;
    b->p[b->n] = '\0';
}
void sb_str(SB *b, const char *s) { sb_add(b, s, strlen(s)); }

static void fmt_float(double d, char *buf, size_t sz) {
    if (isnan(d)) { snprintf(buf, sz, "nan"); return; }
    if (isinf(d)) { snprintf(buf, sz, d < 0 ? "-inf" : "inf"); return; }
    for (int prec = 15; prec <= 17; prec++) {
        snprintf(buf, sz, "%.*g", prec, d);
        if (strtod(buf, NULL) == d) break;
    }
    if (!strchr(buf, '.') && !strchr(buf, 'e') && !strchr(buf, 'n')) strncat(buf, ".0", sz - strlen(buf) - 1);
}

void fmt_val(const Val *v, SB *b, int quote) {
    char tmp[64];
    switch (v->t) {
    case V_UNSET: case V_NULL: sb_str(b, "null"); break;
    case V_INT: snprintf(tmp, sizeof tmp, "%lld", v->i); sb_str(b, tmp); break;
    case V_FLOAT: fmt_float(v->f, tmp, sizeof tmp); sb_str(b, tmp); break;
    case V_BOOL: sb_str(b, v->b ? "true" : "false"); break;
    case V_STR:
        if (!quote) { sb_add(b, v->s, v->n); break; }
        sb_str(b, "\"");
        for (size_t k = 0; k < v->n; k++) {
            char c = v->s[k];
            if (c == '"') sb_str(b, "\\\"");
            else if (c == '\\') sb_str(b, "\\\\");
            else if (c == '\n') sb_str(b, "\\n");
            else sb_add(b, &c, 1);
        }
        sb_str(b, "\"");
        break;
    case V_ARR: case V_TUPLE:
        sb_str(b, v->t == V_ARR ? "[" : "(");
        for (size_t k = 0; k < v->cnt; k++) {
            if (k) sb_str(b, ", ");
            fmt_val(v->v[k], b, 1);
        }
        sb_str(b, v->t == V_ARR ? "]" : ")");
        break;
    case V_REC:
        if (v->sname) { sb_str(b, v->sname); sb_str(b, "("); } else sb_str(b, "{");
        for (size_t k = 0; k < v->cnt; k++) {
            if (k) sb_str(b, ", ");
            sb_str(b, v->fnames[k]);
            sb_str(b, ": ");
            fmt_val(v->v[k], b, 1);
        }
        sb_str(b, v->sname ? ")" : "}");
        break;
    case V_DB: sb_str(b, "<database "); sb_add(b, v->s ? v->s : "", v->n); sb_str(b, ">"); break;
    case V_ENUM:
        if (v->sname) { sb_str(b, v->sname); sb_str(b, "."); }
        sb_str(b, v->s ? v->s : "?");
        if (v->cnt) {
            sb_str(b, "(");
            for (size_t k = 0; k < v->cnt; k++) {
                if (k) sb_str(b, ", ");
                fmt_val(v->v[k], b, 1);
            }
            sb_str(b, ")");
        }
        break;
    case V_MAP:
        sb_str(b, "{");
        for (size_t k = 0; k < v->cnt; k++) {
            if (k) sb_str(b, ", ");
            fmt_val(v->keys[k], b, 1);
            sb_str(b, ": ");
            fmt_val(v->v[k], b, 1);
        }
        sb_str(b, "}");
        break;
    }
}

static int is_num(const Val *v) { return v->t == V_INT || v->t == V_FLOAT; }
static double as_f(const Val *v) { return v->t == V_INT ? (double)v->i : v->f; }

int val_eq(const Val *a, const Val *b) {
    if (a->t == V_NULL || b->t == V_NULL) return a->t == b->t;
    if (is_num(a) && is_num(b)) return a->t == V_INT && b->t == V_INT ? a->i == b->i : as_f(a) == as_f(b);
    if (a->t != b->t) return 0;
    switch (a->t) {
    case V_BOOL: return a->b == b->b;
    case V_STR: return a->n == b->n && memcmp(a->s, b->s, a->n) == 0;
    case V_ARR: case V_TUPLE:
        if (a->cnt != b->cnt) return 0;
        for (size_t k = 0; k < a->cnt; k++) if (!val_eq(a->v[k], b->v[k])) return 0;
        return 1;
    case V_REC:
        if (a->cnt != b->cnt) return 0;
        for (size_t k = 0; k < a->cnt; k++)
            if (strcmp(a->fnames[k], b->fnames[k]) || !val_eq(a->v[k], b->v[k])) return 0;
        return 1;
    case V_DB: return a->ptr == b->ptr;
    case V_ENUM:
        if (!a->sname || !b->sname || strcmp(a->sname, b->sname) || strcmp(a->s, b->s) || a->cnt != b->cnt) return 0;
        for (size_t k = 0; k < a->cnt; k++) if (!val_eq(a->v[k], b->v[k])) return 0;
        return 1;
    case V_MAP:
        if (a->cnt != b->cnt) return 0;
        for (size_t k = 0; k < a->cnt; k++) {
            size_t j;
            for (j = 0; j < b->cnt; j++) if (val_eq(a->keys[k], b->keys[j])) break;
            if (j == b->cnt || !val_eq(a->v[k], b->v[j])) return 0;
        }
        return 1;
    default: return 0;
    }
}

/* semantik nilai: agregat disalin saat assignment / pengikatan argumen */
Val *val_copy(I *it, const Val *v) {
    if (v->t != V_ARR && v->t != V_TUPLE && v->t != V_REC && v->t != V_MAP && v->t != V_ENUM) return (Val *)v;
    Val *c = nv(it, v->t);
    c->sname = v->sname;
    c->s = v->t == V_ENUM ? v->s : NULL;
    c->owned = v->owned;
    for (size_t k = 0; k < v->cnt; k++) {
        grow(it, c);
        c->v[c->cnt] = val_copy(it, v->v[k]);
        if (v->t == V_MAP) c->keys[c->cnt] = v->keys[k];
        if (v->t == V_REC) c->fnames[c->cnt] = v->fnames[k];
        c->cnt++;
    }
    return c;
}

/* ---------- lingkup ---------- */

static Scope *scope_new(I *it, Scope *parent) {
    Scope *s = arena_alloc(it->ar, sizeof *s);
    s->parent = parent;
    return s;
}

static Var *var_find(Scope *sc, const char *name) {
    for (; sc; sc = sc->parent)
        for (Var *v = sc->vars; v; v = v->next)
            if (strcmp(v->name, name) == 0) return v;
    return NULL;
}

static Var *var_declare(I *it, Scope *sc, const char *name, Val *val) {
    Var *v = arena_alloc(it->ar, sizeof *v);
    v->name = name;
    v->v = val;
    v->next = sc->vars;
    sc->vars = v;
    return v;
}

/* ---------- tipe ---------- */

const Node *find_struct(I *it, const char *name) {
    for (size_t k = 0; k < it->structs.n; k++)
        if (strcmp(it->structs.v[k]->text, name) == 0) return it->structs.v[k];
    return NULL;
}

const Node *find_enum(I *it, const char *name) {
    for (size_t k = 0; k < it->enums.n; k++)
        if (strcmp(it->enums.v[k]->text, name) == 0) return it->enums.v[k];
    return NULL;
}

/* 0 = ok, 1 = T001, 3 = T003 */
static int type_ok(I *it, const Node *ty, Val **pv, char *why, size_t wn) {
    Val *v = *pv;
    if (ty->flags & F_BORROW) return type_ok(it, ty->a, pv, why, wn);
    if (v->t == V_NULL) {
        if (ty->flags & F_OPTIONAL) return 0;
        if (!strcmp(ty->text, "Option")) return 0;
        snprintf(why, wn, "null hanya sah untuk tipe Option (tulis %s?)", ty->text);
        return 3;
    }
    const char *nm = ty->text;
    int ok;
    if (!strcmp(nm, "Int")) ok = v->t == V_INT;
    else if (!strcmp(nm, "Float")) {
        ok = is_num(v);
        if (ok && v->t == V_INT) *pv = mk_float(it, (double)v->i);
    } else if (!strcmp(nm, "Bool")) ok = v->t == V_BOOL;
    else if (!strcmp(nm, "String")) ok = v->t == V_STR;
    else if (!strcmp(nm, "Byte")) ok = v->t == V_INT && v->i >= 0 && v->i <= 255;
    else if (!strcmp(nm, "Array")) ok = v->t == V_ARR;
    else if (!strcmp(nm, "Map")) ok = v->t == V_MAP;
    else if (!strcmp(nm, "Tuple")) ok = v->t == V_TUPLE;
    else if (find_struct(it, nm)) ok = v->t == V_REC && v->sname && !strcmp(v->sname, nm);
    else if (find_enum(it, nm)) ok = v->t == V_ENUM && v->sname && !strcmp(v->sname, nm);
    else ok = 1; /* Option/Result/generik: pemeriksaan penuh menunggu M2 */
    if (!ok) snprintf(why, wn, "diharapkan tipe %s, nilai bertipe %s", nm, tname(v));
    return ok ? 0 : 1;
}

void check_declared(I *it, const Node *at, const Node *ty, Val **pv) {
    char why[160];
    int r = type_ok(it, ty, pv, why, sizeof why);
    if (r) rt_fail(it, at, r == 3 ? "MORC-T003" : "MORC-T001", "%s", why);
}

Val *enum_new(I *it, const Node *at, const Node *ed, const char *variant, Val **args, size_t n) {
    const Node *var = NULL;
    for (size_t k = 0; k < ed->kids.n; k++)
        if (!strcmp(ed->kids.v[k]->text, variant)) var = ed->kids.v[k];
    if (!var) rt_fail(it, at, "MORC-S001", "enum '%s' tidak punya varian '%s'", ed->text, variant);
    if (n != var->kids.n)
        rt_fail(it, at, "MORC-S004", "varian '%s.%s' butuh %zu argumen, diberi %zu", ed->text, variant, var->kids.n, n);
    Val *e = nv(it, V_ENUM);
    e->sname = ed->text;
    e->s = (char *)var->text;
    for (size_t k = 0; k < n; k++) {
        Val *a = args[k];
        check_declared(it, at, var->kids.v[k], &a);
        seq_push(it, e, a);
    }
    return e;
}

/* ---------- izin (SENTINEL, M3: pemeriksaan runtime) ---------- */

static int perm_covers(const char *granted, const char *want) {
    size_t n = strlen(granted);
    return strncmp(granted, want, n) == 0 && (want[n] == '\0' || want[n] == '.');
}

void perm_check(I *it, const Node *at, const char *perm) {
    for (size_t k = 0; k < it->deny.n; k++)
        if (perm_covers(it->deny.v[k]->text, perm))
            rt_fail(it, at, "MORC-X001", "izin '%s' ditolak oleh 'deny %s'", perm, it->deny.v[k]->text);
    int default_deny = !strcmp(it->profile, "strict") || !strcmp(it->profile, "server") ||
                       !strcmp(it->profile, "mobile");
    if (!default_deny) return;
    for (size_t k = 0; k < it->allow.n; k++)
        if (perm_covers(it->allow.v[k]->text, perm)) return;
    rt_fail(it, at, "MORC-X001", "izin '%s' tidak diberikan pada profil '%s' (tambahkan 'allow %s')", perm,
            it->profile, perm);
}

static void handle_directive(I *it, const Node *n) {
    if (n->kind == N_SECURITY) {
        if (!strcmp(n->text, "sandbox"))
            rt_fail(it, n, "MORC-X006", "isolasi 'sandbox' belum tersedia di platform ini; profil tidak dijalankan secara lebih lemah");
        if (!strcmp(n->text, "custom"))
            rt_fail(it, n, "MORC-R005", "profil 'custom' belum diimplementasikan (format profil belum ditetapkan)");
        snprintf(it->profile, sizeof it->profile, "%s", n->text);
        return;
    }
    NodeVec *mine = n->kind == N_ALLOW ? &it->allow : &it->deny;
    NodeVec *other = n->kind == N_ALLOW ? &it->deny : &it->allow;
    for (size_t k = 0; k < other->n; k++)
        if (!strcmp(other->v[k]->text, n->text))
            rt_fail(it, n, "MORC-X005", "'%s' dideklarasikan sebagai allow sekaligus deny", n->text);
    nodevec_push(it->ar, mine, (Node *)n);
}

/* ---------- ekspresi ---------- */

static long long parse_int(I *it, const Node *n) {
    char buf[64];
    size_t j = 0;
    for (const char *p = n->text; *p && j < sizeof buf - 1; p++)
        if (*p != '_') buf[j++] = *p;
    buf[j] = '\0';
    errno = 0;
    char *end;
    long long v = (buf[0] == '0' && (buf[1] == 'x' || buf[1] == 'X')) ? strtoll(buf + 2, &end, 16)
                                                                      : strtoll(buf, &end, 10);
    if (errno == ERANGE) rt_fail(it, n, "MORC-R004", "literal bilangan bulat di luar rentang Int 64-bit");
    return v;
}

void need_bool(I *it, const Node *at, const Val *v, const char *what) {
    if (v->t != V_BOOL) rt_fail(it, at, "MORC-T001", "%s harus bertipe Bool, bukan %s", what, tname(v));
}

static Val *num_result(I *it, const Node *n, const char *op, const Val *l, const Val *r) {
    int both_int = l->t == V_INT && r->t == V_INT;
    long long z;
    if (!strcmp(op, "+")) {
        if (both_int) { if (__builtin_add_overflow(l->i, r->i, &z)) rt_fail(it, n, "MORC-R004", "overflow Int pada penjumlahan"); return mk_int(it, z); }
        return mk_float(it, as_f(l) + as_f(r));
    }
    if (!strcmp(op, "-")) {
        if (both_int) { if (__builtin_sub_overflow(l->i, r->i, &z)) rt_fail(it, n, "MORC-R004", "overflow Int pada pengurangan"); return mk_int(it, z); }
        return mk_float(it, as_f(l) - as_f(r));
    }
    if (!strcmp(op, "*")) {
        if (both_int) { if (__builtin_mul_overflow(l->i, r->i, &z)) rt_fail(it, n, "MORC-R004", "overflow Int pada perkalian"); return mk_int(it, z); }
        return mk_float(it, as_f(l) * as_f(r));
    }
    if (as_f(r) == 0.0) rt_fail(it, n, "MORC-R002", "pembagian dengan nol");
    if (!strcmp(op, "/")) return mk_float(it, as_f(l) / as_f(r));
    if (!strcmp(op, "//")) {
        if (both_int) {
            if (l->i == LLONG_MIN && r->i == -1) rt_fail(it, n, "MORC-R004", "overflow Int pada pembagian bulat");
            long long q = l->i / r->i;
            if ((l->i % r->i != 0) && ((l->i < 0) != (r->i < 0))) q--;
            return mk_int(it, q);
        }
        return mk_float(it, floor(as_f(l) / as_f(r)));
    }
    /* % */
    if (both_int) {
        if (r->i == -1) return mk_int(it, 0);
        long long m = l->i % r->i;
        if (m != 0 && ((m < 0) != (r->i < 0))) m += r->i;
        return mk_int(it, m);
    }
    double m = fmod(as_f(l), as_f(r));
    if (m != 0 && ((m < 0) != (as_f(r) < 0))) m += as_f(r);
    return mk_float(it, m);
}

Val *binop(I *it, const Node *n, const char *op, Val *l, Val *r) {
    if (!strcmp(op, "==") || !strcmp(op, "!=")) {
        if (l->t != V_NULL && r->t != V_NULL && l->t != r->t && !(is_num(l) && is_num(r)))
            rt_fail(it, n, "MORC-T002", "operator '%s' tidak didefinisikan untuk %s dan %s", op, tname(l), tname(r));
        int eq = val_eq(l, r);
        return mk_bool(it, op[0] == '=' ? eq : !eq);
    }
    if (!strcmp(op, "<") || !strcmp(op, "<=") || !strcmp(op, ">") || !strcmp(op, ">=")) {
        int c;
        if (is_num(l) && is_num(r)) {
            double a = as_f(l), b = as_f(r);
            if (l->t == V_INT && r->t == V_INT) c = l->i < r->i ? -1 : l->i > r->i;
            else c = a < b ? -1 : a > b;
        } else if (l->t == V_STR && r->t == V_STR) {
            size_t m = l->n < r->n ? l->n : r->n;
            c = memcmp(l->s, r->s, m);
            if (c == 0) c = l->n < r->n ? -1 : l->n > r->n;
        } else {
            rt_fail(it, n, "MORC-T002", "operator '%s' tidak didefinisikan untuk %s dan %s", op, tname(l), tname(r));
        }
        int res = op[1] == '=' ? (op[0] == '<' ? c <= 0 : c >= 0) : (op[0] == '<' ? c < 0 : c > 0);
        return mk_bool(it, res);
    }
    if (!strcmp(op, "+") && l->t == V_STR && r->t == V_STR) {
        Val *s = nv(it, V_STR);
        s->s = arena_alloc(it->ar, l->n + r->n + 1);
        memcpy(s->s, l->s, l->n);
        memcpy(s->s + l->n, r->s, r->n);
        s->n = l->n + r->n;
        return s;
    }
    if (is_num(l) && is_num(r)) return num_result(it, n, op, l, r);
    rt_fail(it, n, "MORC-T002", "operator '%s' tidak didefinisikan untuk %s dan %s", op, tname(l), tname(r));
}

static Val *eval_binary(I *it, Scope *sc, const Node *n) {
    const char *op = n->text;
    if (!strcmp(op, "and") || !strcmp(op, "or")) {
        Val *l = eval(it, sc, n->a);
        need_bool(it, n->a, l, "operand logika");
        int is_and = op[0] == 'a';
        if (is_and ? !l->b : l->b) return l;
        Val *r = eval(it, sc, n->b);
        need_bool(it, n->b, r, "operand logika");
        return r;
    }
    if (!strcmp(op, "??")) {
        Val *l = eval(it, sc, n->a);
        return l->t == V_NULL ? eval(it, sc, n->b) : l;
    }
    Val *l = eval(it, sc, n->a), *r = eval(it, sc, n->b);
    return binop(it, n, op, l, r);
}

Val *map_find(const Val *m, const Val *k) {
    for (size_t j = 0; j < m->cnt; j++)
        if (val_eq(m->keys[j], k)) return m->v[j];
    return NULL;
}

void map_put(I *it, Val *m, Val *k, Val *v) {
    for (size_t j = 0; j < m->cnt; j++)
        if (val_eq(m->keys[j], k)) { m->v[j] = v; return; }
    grow(it, m);
    m->keys[m->cnt] = k;
    m->v[m->cnt++] = v;
}

Val *rec_get(const Val *r, const char *name) {
    for (size_t j = 0; j < r->cnt; j++)
        if (!strcmp(r->fnames[j], name)) return r->v[j];
    return NULL;
}

Val *member_get(I *it, const Node *at, Val *b, const char *name) {
    if (b->t != V_REC) rt_fail(it, at, "MORC-T002", "akses anggota '.%s' tidak berlaku untuk %s", name, tname(b));
    Val *f = rec_get(b, name);
    if (!f) rt_fail(it, at, "MORC-S001", "tidak ada anggota '%s' pada %s", name, tname(b));
    return f;
}

Val *index_get(I *it, const Node *at, const Node *at_idx, Val *b, Val *ix) {
    if (b->t == V_ARR || b->t == V_TUPLE) {
        if (ix->t != V_INT) rt_fail(it, at_idx, "MORC-T001", "indeks harus Int, bukan %s", tname(ix));
        if (ix->i < 0 || (size_t)ix->i >= b->cnt)
            rt_fail(it, at, "MORC-R001", "indeks %lld di luar batas (panjang %zu)", ix->i, b->cnt);
        return b->v[ix->i];
    }
    if (b->t == V_MAP) {
        Val *f = map_find(b, ix);
        if (!f) rt_fail(it, at, "MORC-R001", "kunci tidak ditemukan di Map");
        return f;
    }
    rt_fail(it, at, "MORC-T002", "operator indeks tidak berlaku untuk %s", tname(b));
}

void set_member(I *it, const Node *at, Val *b, const char *name, Val *val) {
    if (b->t != V_REC) rt_fail(it, at, "MORC-T002", "assignment anggota tidak berlaku untuk %s", tname(b));
    for (size_t k = 0; k < b->cnt; k++)
        if (!strcmp(b->fnames[k], name)) {
            if (b->v[k]->t != V_NULL && val->t != V_NULL && b->v[k]->t != val->t && !(b->v[k]->t == V_FLOAT && val->t == V_INT))
                rt_fail(it, at, "MORC-T001", "tipe field '%s' tidak boleh berubah (dari %s ke %s)", name, tname(b->v[k]), tname(val));
            if (b->v[k]->t == V_FLOAT && val->t == V_INT) val = mk_float(it, (double)val->i);
            b->v[k] = val;
            return;
        }
    rt_fail(it, at, "MORC-S001", "tidak ada anggota '%s' pada %s", name, tname(b));
}

void set_index(I *it, const Node *at, const Node *at_idx, Val *b, Val *ix, Val *val) {
    if (b->t == V_ARR) {
        if (ix->t != V_INT) rt_fail(it, at_idx, "MORC-T001", "indeks harus Int, bukan %s", tname(ix));
        if (ix->i < 0 || (size_t)ix->i >= b->cnt)
            rt_fail(it, at, "MORC-R001", "indeks %lld di luar batas (panjang %zu)", ix->i, b->cnt);
        b->v[ix->i] = val;
        return;
    }
    if (b->t == V_MAP) { map_put(it, b, ix, val); return; }
    rt_fail(it, at, "MORC-T002", "assignment indeks tidak berlaku untuk %s", tname(b));
}

Val *fs_read(I *it, const Node *at, Val *path) {
    perm_check(it, at, "filesystem.read");
    if (path->t != V_STR) rt_fail(it, at, "MORC-T001", "fs.read() butuh String");
    FILE *f = fopen(path->s, "rb");
    if (!f) rt_fail(it, at, "MORC-R006", "tidak dapat membaca '%s': %s", path->s, strerror(errno));
    SB sb = {0};
    char buf[4096];
    size_t r;
    while ((r = fread(buf, 1, sizeof buf, f)) > 0) sb_add(&sb, buf, r);
    fclose(f);
    Val *s = mk_str(it, sb.p ? sb.p : "", sb.n);
    free(sb.p);
    return s;
}

static Val *lookup(I *it, Scope *sc, const Node *n) {
    Var *v = var_find(sc, n->text);
    if (!v) rt_fail(it, n, "MORC-S001", "nama '%s' tidak terdefinisi", n->text);
    if (v->moved) rt_fail(it, n, "MORC-M001", "'%s' sudah dipindahkan dengan 'move' dan tidak boleh dipakai lagi", n->text);
    if (v->computed) return eval(it, it->globals, v->expr);
    if (v->v->t == V_UNSET) rt_fail(it, n, "MORC-S005", "variabel '%s' dipakai sebelum diberi nilai", n->text);
    return v->v;
}

/* nilai owned tidak boleh disalin implisit dari sebuah "tempat" (variabel/anggota/indeks) */
Val *take_value(I *it, const Node *expr, Val *v) {
    if (v->t == V_REC && v->owned && (expr->kind == N_IDENT || expr->kind == N_MEMBER || expr->kind == N_INDEX))
        rt_fail(it, expr, "MORC-M005", "nilai owned '%s' tidak boleh disalin implisit; gunakan 'move' atau 'borrow'", tname(v));
    return val_copy(it, v);
}

/* ---------- panggilan ---------- */

static const Node *find_func(I *it, const char *name) {
    for (size_t k = 0; k < it->funcs.n; k++)
        if (strcmp(it->funcs.v[k]->text, name) == 0) return it->funcs.v[k];
    return NULL;
}


static Args eval_args(I *it, Scope *sc, const Node *call) {
    Args a;
    a.n = call->kids.n;
    a.v = arena_alloc(it->ar, (a.n + 1) * sizeof *a.v);
    a.names = arena_alloc(it->ar, (a.n + 1) * sizeof *a.names);
    a.exprs = arena_alloc(it->ar, (a.n + 1) * sizeof *a.exprs);
    for (size_t k = 0; k < a.n; k++) {
        const Node *arg = call->kids.v[k];
        a.names[k] = arg->text;
        a.exprs[k] = arg->a;
        a.v[k] = eval(it, sc, arg->a);
    }
    return a;
}

static Val *call_user(I *it, const Node *call, const Node *fn, Args *a) {
    if (it->depth >= MAX_DEPTH)
        rt_fail(it, call, "MORC-R003", "batas kedalaman rekursi (%d) terlampaui", MAX_DEPTH);
    size_t np = fn->kids.n;
    if (a->n != np)
        rt_fail(it, call, "MORC-S004", "fungsi '%s' butuh %zu argumen, diberi %zu", fn->text, np, a->n);
    Scope *fs = scope_new(it, it->globals);
    for (size_t k = 0; k < np; k++) {
        const Node *pm = fn->kids.v[k];
        size_t idx = k;
        if (a->names[k]) {
            idx = np;
            for (size_t j = 0; j < np; j++)
                if (!strcmp(fn->kids.v[j]->text, a->names[k])) idx = j;
            if (idx == np) rt_fail(it, call, "MORC-S004", "fungsi '%s' tidak punya parameter '%s'", fn->text, a->names[k]);
        }
        (void)pm;
        const Node *param = fn->kids.v[idx];
        int by_ref = param->a && (param->a->flags & F_BORROW);
        Val *val = by_ref ? a->v[k] : take_value(it, a->exprs[k], a->v[k]);
        if (param->a) check_declared(it, a->exprs[k], param->a, &val);
        Var *pv = var_declare(it, fs, param->text, val);
        pv->type = param->a;
    }
    it->depth++;
    it->ret = NULL;
    Status st = exec_block(it, fs, fn->b);
    it->depth--;
    if (st == ST_STOP || st == ST_SKIP) rt_fail(it, it->sig, "MORC-S006", "'%s' di luar loop", st == ST_STOP ? "stop" : "skip");
    Val *res = st == ST_GIVE && it->ret ? it->ret : mk_null(it);
    it->ret = NULL;
    if (fn->a) check_declared(it, fn, fn->a, &res);
    /* pascasyarat */
    Scope *es = scope_new(it, fs);
    var_declare(it, es, "result", res);
    for (size_t k = 0; k < fn->b->kids.n; k++) {
        const Node *s = fn->b->kids.v[k];
        if (s->kind != N_ENSURE) continue;
        Val *c = eval(it, es, s->a);
        need_bool(it, s->a, c, "pascasyarat");
        if (!c->b) rt_fail(it, s, "MORC-C002", "pascasyarat (ensure) gagal pada fungsi '%s'", fn->text);
    }
    return res;
}

Val *construct(I *it, const Node *call, const Node *st, Args *a) {
    size_t nf = st->kids.n;
    if (a->n != nf)
        rt_fail(it, call, "MORC-S004", "'%s' butuh %zu field, diberi %zu", st->text, nf, a->n);
    Val *r = nv(it, V_REC);
    r->sname = st->text;
    r->owned = (st->flags & F_OWNED) != 0;
    for (size_t k = 0; k < nf; k++) {
        size_t idx = k;
        if (a->names[k]) {
            idx = nf;
            for (size_t j = 0; j < nf; j++)
                if (!strcmp(st->kids.v[j]->text, a->names[k])) idx = j;
            if (idx == nf) rt_fail(it, call, "MORC-S001", "'%s' tidak punya field '%s'", st->text, a->names[k]);
        }
        const Node *f = st->kids.v[idx];
        Val *val = take_value(it, a->exprs[k], a->v[k]);
        check_declared(it, a->exprs[k], f->a, &val);
        grow(it, r);
        r->fnames[r->cnt] = (char *)f->text;
        r->v[r->cnt++] = val;
    }
    return r;
}

static void need_args(I *it, const Node *call, const Args *a, size_t n, const char *name) {
    if (a->n != n) rt_fail(it, call, "MORC-S004", "%s butuh %zu argumen, diberi %zu", name, n, a->n);
}

Val *builtin(I *it, const Node *call, const char *name, Args *a, int *found) {
    *found = 1;
    if (!strcmp(name, "len")) {
        need_args(it, call, a, 1, "len");
        Val *x = a->v[0];
        if (x->t == V_STR) {
            long long c = 0;
            for (size_t k = 0; k < x->n; k++) if (((unsigned char)x->s[k] & 0xC0) != 0x80) c++;
            return mk_int(it, c);
        }
        if (x->t == V_ARR || x->t == V_TUPLE || x->t == V_MAP) return mk_int(it, (long long)x->cnt);
        rt_fail(it, call, "MORC-T001", "len() tidak berlaku untuk %s", tname(x));
    }
    if (!strcmp(name, "push")) {
        need_args(it, call, a, 2, "push");
        if (a->v[0]->t != V_ARR) rt_fail(it, call, "MORC-T001", "push() butuh Array, bukan %s", tname(a->v[0]));
        seq_push(it, a->v[0], take_value(it, a->exprs[1], a->v[1]));
        return mk_null(it);
    }
    if (!strcmp(name, "range")) {
        need_args(it, call, a, 2, "range");
        if (a->v[0]->t != V_INT || a->v[1]->t != V_INT) rt_fail(it, call, "MORC-T001", "range() butuh dua Int");
        long long lo = a->v[0]->i, hi = a->v[1]->i;
        size_t maxr = morc_env_limit("MORC_MAX_RANGE", MORC_DEFAULT_MAX_RANGE);
        if (hi > lo && (unsigned long long)hi - (unsigned long long)lo > (unsigned long long)maxr)
            rt_fail(it, call, "MORC-R003", "range() terlalu besar (maks %zu elemen; ubah dengan MORC_MAX_RANGE)", maxr);
        Val *arr = nv(it, V_ARR);
        for (long long x = lo; x < hi; x++) seq_push(it, arr, mk_int(it, x));
        return arr;
    }
    if (!strcmp(name, "to_string")) {
        need_args(it, call, a, 1, "to_string");
        SB sb = {0};
        fmt_val(a->v[0], &sb, 0);
        Val *s = mk_str(it, sb.p ? sb.p : "", sb.n);
        free(sb.p);
        return s;
    }
    if (!strcmp(name, "to_float")) {
        need_args(it, call, a, 1, "to_float");
        Val *x = a->v[0];
        if (is_num(x)) return mk_float(it, as_f(x));
        if (x->t == V_STR) {
            char *end;
            double d = strtod(x->s, &end);
            if (x->n && *end == '\0') return mk_float(it, d);
        }
        rt_fail(it, call, "MORC-T001", "tidak dapat mengonversi %s ke Float", tname(x));
    }
    if (!strcmp(name, "to_int")) {
        need_args(it, call, a, 1, "to_int");
        Val *x = a->v[0];
        if (x->t == V_INT) return x;
        if (x->t == V_FLOAT) {
            if (!(x->f > -9.2e18 && x->f < 9.2e18)) rt_fail(it, call, "MORC-R004", "Float di luar rentang Int");
            return mk_int(it, (long long)x->f);
        }
        if (x->t == V_STR) {
            char *end;
            errno = 0;
            long long v = strtoll(x->s, &end, 10);
            if (x->n && *end == '\0' && errno == 0) return mk_int(it, v);
        }
        rt_fail(it, call, "MORC-T001", "tidak dapat mengonversi %s ke Int", tname(x));
    }
    *found = 0;
    return NULL;
}

static Val *eval_call(I *it, Scope *sc, const Node *n) {
    const Node *callee = n->a;
    if (callee->kind == N_MEMBER && callee->a->kind == N_IDENT && !strcmp(callee->a->text, "fs") &&
        !var_find(sc, "fs")) {
        Args a = eval_args(it, sc, n);
        if (!strcmp(callee->text, "read")) {
            need_args(it, n, &a, 1, "fs.read");
            return fs_read(it, n, a.v[0]);
        }
        rt_fail(it, n, "MORC-S001", "fs.%s tidak terdefinisi", callee->text);
    }
    if (callee->kind == N_MEMBER && callee->a->kind == N_IDENT && !var_find(sc, callee->a->text)) {
        const Node *ed = find_enum(it, callee->a->text);
        if (ed) {
            Args a = eval_args(it, sc, n);
            for (size_t k = 0; k < a.n; k++) a.v[k] = take_value(it, a.exprs[k], a.v[k]);
            return enum_new(it, n, ed, callee->text, a.v, a.n);
        }
    }
    if (callee->kind != N_IDENT) rt_fail(it, n, "MORC-T002", "ekspresi ini tidak dapat dipanggil");
    const Node *fn = find_func(it, callee->text);
    const Node *st = fn ? NULL : find_struct(it, callee->text);
    Args a = eval_args(it, sc, n);
    if (fn) return call_user(it, n, fn, &a);
    if (st) return construct(it, n, st, &a);
    int found;
    Val *r = builtin(it, n, callee->text, &a, &found);
    if (found) return r;
    rt_fail(it, callee, "MORC-S001", "fungsi '%s' tidak terdefinisi", callee->text);
}

static Val *eval(I *it, Scope *sc, const Node *n) {
    switch (n->kind) {
    case N_INT: return mk_int(it, parse_int(it, n));
    case N_FLOAT: {
        char buf[64];
        size_t j = 0;
        for (const char *p = n->text; *p && j < sizeof buf - 1; p++) if (*p != '_') buf[j++] = *p;
        buf[j] = '\0';
        return mk_float(it, strtod(buf, NULL));
    }
    case N_BOOL: return mk_bool(it, n->text[0] == 't');
    case N_NULLLIT: return mk_null(it);
    case N_STR:
        if (n->kids.n == 0) return mk_str(it, n->text, strlen(n->text));
        else {
            SB sb = {0};
            for (size_t k = 0; k < n->kids.n; k++) {
                const Node *p = n->kids.v[k];
                if (p->kind == N_STRLIT) sb_str(&sb, p->text);
                else fmt_val(eval(it, sc, p->a), &sb, 0);
            }
            Val *s = mk_str(it, sb.p ? sb.p : "", sb.n);
            free(sb.p);
            return s;
        }
    case N_IDENT: return lookup(it, sc, n);
    case N_BINARY: return eval_binary(it, sc, n);
    case N_UNARY: {
        Val *x = eval(it, sc, n->a);
        if (n->text[0] == 'n') {
            need_bool(it, n->a, x, "operand 'not'");
            return mk_bool(it, !x->b);
        }
        if (x->t == V_INT) {
            if (x->i == LLONG_MIN) rt_fail(it, n, "MORC-R004", "overflow Int pada negasi");
            return mk_int(it, -x->i);
        }
        if (x->t == V_FLOAT) return mk_float(it, -x->f);
        rt_fail(it, n, "MORC-T002", "operator '-' tidak didefinisikan untuk %s", tname(x));
    }
    case N_MOVE: {
        if (n->a->kind != N_IDENT) rt_fail(it, n, "MORC-T001", "'move' hanya berlaku untuk variabel");
        Val *x = lookup(it, sc, n->a);
        Var *v = var_find(sc, n->a->text);
        v->moved = 1;
        return x;
    }
    case N_BORROW: return eval(it, sc, n->a);
    case N_CALL: return eval_call(it, sc, n);
    case N_MEMBER: {
        if (n->a->kind == N_IDENT && !var_find(sc, n->a->text)) {
            const Node *ed = find_enum(it, n->a->text);
            if (ed) return enum_new(it, n, ed, n->text, NULL, 0);
        }
        return member_get(it, n, eval(it, sc, n->a), n->text);
    }
    case N_INDEX: {
        Val *b = eval(it, sc, n->a), *ix = eval(it, sc, n->b);
        return index_get(it, n, n->b, b, ix);
    }
    case N_TUPLE: case N_ARRAY: {
        Val *a = nv(it, n->kind == N_TUPLE ? V_TUPLE : V_ARR);
        for (size_t k = 0; k < n->kids.n; k++) seq_push(it, a, take_value(it, n->kids.v[k], eval(it, sc, n->kids.v[k])));
        return a;
    }
    case N_RECORD: {
        Val *r = nv(it, V_REC);
        for (size_t k = 0; k < n->kids.n; k++) {
            const Node *p = n->kids.v[k];
            if (rec_get(r, p->text)) rt_fail(it, p, "MORC-S002", "field '%s' duplikat", p->text);
            grow(it, r);
            r->fnames[r->cnt] = (char *)p->text;
            r->v[r->cnt++] = take_value(it, p->a, eval(it, sc, p->a));
        }
        return r;
    }
    case N_MAP: {
        Val *m = nv(it, V_MAP);
        for (size_t k = 0; k < n->kids.n; k++) {
            const Node *p = n->kids.v[k];
            map_put(it, m, eval(it, sc, p->a), take_value(it, p->b, eval(it, sc, p->b)));
        }
        return m;
    }
    case N_EMPTYBRACE: return nv(it, V_MAP);
    case N_SQL: {
        Val *dbv = lookup(it, sc, n);
        const char **names = arena_alloc(it->ar, (n->kids.n + 1) * sizeof *names);
        Val **vals = arena_alloc(it->ar, (n->kids.n + 1) * sizeof *vals);
        for (size_t k = 0; k < n->kids.n; k++) {
            names[k] = n->kids.v[k]->text2;
            vals[k] = eval(it, sc, n->kids.v[k]);
        }
        return db_exec(it, n, dbv, n->text2, names, vals, n->kids.n);
    }
    default: rt_fail(it, n, "MORC-R005", "ekspresi '%s' belum diimplementasikan", node_kind_name(n->kind));
    }
}

/* ---------- pernyataan ---------- */

static void assign_var(I *it, const Node *at, Var *var, Val *val) {
    if (var->is_const) rt_fail(it, at, "MORC-S009", "'%s' adalah const dan tidak dapat diubah", var->name);
    if (var->computed) rt_fail(it, at, "MORC-S007", "'%s' adalah computed; ubah state sumbernya", var->name);
    if (var->type) {
        check_declared(it, at, var->type, &val);
    } else if (var->v->t != V_UNSET) {
        VT old = var->v->t, nw = val->t;
        if (nw == V_NULL) {
            if (!var->optional && old != V_NULL)
                rt_fail(it, at, "MORC-T003", "null hanya sah untuk tipe Option; '%s' bertipe %s", var->name, tname(var->v));
        } else if (old != V_NULL && old != nw) {
            if (old == V_FLOAT && nw == V_INT) val = mk_float(it, (double)val->i);
            else
                rt_fail(it, at, "MORC-T001", "tipe '%s' tidak boleh berubah (dari %s ke %s)", var->name, tname(var->v), tname(val));
        }
    }
    if (val->t == V_NULL) var->optional = 1;
    var->v = val;
    var->moved = 0;
}

static void exec_assign(I *it, Scope *sc, const Node *n) {
    const Node *t = n->a;
    if (t->kind == N_IDENT) {
        Var *var = var_find(sc, t->text);
        if (!n->c) { /* deklarasi tanpa nilai: x: Int */
            Var *nvr = var_declare(it, sc, t->text, nv(it, V_UNSET));
            nvr->type = n->b;
            return;
        }
        Val *val = take_value(it, n->c, eval(it, sc, n->c));
        if (var && !n->b && !(n->flags & F_CONST)) {
            assign_var(it, t, var, val);
            return;
        }
        if (n->b) check_declared(it, n->c, n->b, &val);
        Var *nvr = var_declare(it, sc, t->text, val);
        nvr->type = n->b;
        nvr->is_const = (n->flags & F_CONST) != 0;
        nvr->optional = val->t == V_NULL || (n->b && (n->b->flags & F_OPTIONAL));
        return;
    }
    Val *val = take_value(it, n->c, eval(it, sc, n->c));
    if (t->kind == N_MEMBER) {
        set_member(it, t, eval(it, sc, t->a), t->text, val);
        return;
    }
    Val *b = eval(it, sc, t->a), *ix = eval(it, sc, t->b);
    set_index(it, t, t->b, b, ix, val);
}

/* Pencocokan pola: literal, nama pengikat / "_", atau Enum.Varian(sub-pola...). */
static int pat_match(I *it, Scope *as, const Node *pat, Val *v) {
    if (pat->kind != N_PATTERN) return val_eq(v, eval(it, as, pat));
    const char *dot = strrchr(pat->text, '.');
    if (!dot) {
        if (strcmp(pat->text, "_") != 0) var_declare(it, as, pat->text, v);
        return 1;
    }
    if (v->t != V_ENUM || !v->sname) return 0;
    size_t el = (size_t)(dot - pat->text);
    if (strlen(v->sname) != el || strncmp(v->sname, pat->text, el) != 0 || strcmp(v->s, dot + 1) != 0) return 0;
    if (pat->kids.n != v->cnt) return 0;
    for (size_t k = 0; k < pat->kids.n; k++)
        if (!pat_match(it, as, pat->kids.v[k], v->v[k])) return 0;
    return 1;
}

static Status exec_stmt(I *it, Scope *sc, const Node *n) {
    switch (n->kind) {
    case N_SHOW: {
        SB sb = {0};
        fmt_val(eval(it, sc, n->a), &sb, 0);
        fwrite(sb.p ? sb.p : "", 1, sb.n, it->out);
        fputc('\n', it->out);
        free(sb.p);
        return ST_OK;
    }
    case N_ASSIGN: exec_assign(it, sc, n); return ST_OK;
    case N_EXPRSTMT: eval(it, sc, n->a); return ST_OK;
    case N_GIVE:
        it->ret = n->a ? take_value(it, n->a, eval(it, sc, n->a)) : NULL;
        return ST_GIVE;
    case N_REQUIRE: {
        Val *c = eval(it, sc, n->a);
        need_bool(it, n->a, c, "prasyarat");
        if (!c->b) rt_fail(it, n, "MORC-C001", "prasyarat (require) gagal");
        return ST_OK;
    }
    case N_ENSURE: return ST_OK; /* dievaluasi saat fungsi selesai */
    case N_STOP: it->sig = n; return ST_STOP;
    case N_SKIP: it->sig = n; return ST_SKIP;
    case N_IF: {
        Val *c = eval(it, sc, n->a);
        need_bool(it, n->a, c, "kondisi 'if'");
        if (c->b) return exec_block(it, sc, n->b);
        if (!n->c) return ST_OK;
        return n->c->kind == N_IF ? exec_stmt(it, sc, n->c) : exec_block(it, sc, n->c);
    }
    case N_REPEAT: {
        Val *c = eval(it, sc, n->a);
        if (c->t != V_INT) rt_fail(it, n->a, "MORC-T001", "jumlah 'repeat' harus Int, bukan %s", tname(c));
        for (long long k = 0; k < c->i; k++) {
            Status st = exec_block(it, sc, n->b);
            if (st == ST_STOP) break;
            if (st == ST_GIVE) return st;
        }
        return ST_OK;
    }
    case N_WHILE:
        for (;;) {
            Val *c = eval(it, sc, n->a);
            need_bool(it, n->a, c, "kondisi 'while'");
            if (!c->b) break;
            Status st = exec_block(it, sc, n->b);
            if (st == ST_STOP) break;
            if (st == ST_GIVE) return st;
        }
        return ST_OK;
    case N_FOR: {
        Val *seq = eval(it, sc, n->a);
        if (seq->t != V_ARR && seq->t != V_TUPLE && seq->t != V_MAP)
            rt_fail(it, n->a, "MORC-T001", "'for' butuh Array, Tuple, atau Map; bukan %s", tname(seq));
        size_t total = seq->cnt;
        for (size_t k = 0; k < total && k < seq->cnt; k++) {
            Scope *ls = scope_new(it, sc);
            Val *item = seq->t == V_MAP ? seq->keys[k] : seq->v[k];
            var_declare(it, ls, n->text, take_value(it, n->a, item));
            Status st = exec_block(it, ls, n->b);
            if (st == ST_STOP) break;
            if (st == ST_GIVE) return st;
        }
        return ST_OK;
    }
    case N_MATCH: {
        Val *subj = eval(it, sc, n->a);
        for (size_t k = 0; k < n->kids.n; k++) {
            const Node *arm = n->kids.v[k], *pat = arm->a;
            Scope *as = scope_new(it, sc);
            if (pat_match(it, as, pat, subj)) return exec_block(it, as, arm->b);
        }
        return ST_OK;
    }
    case N_UNSAFE: return exec_block(it, sc, n->b);
    case N_TRANSACTION: {
        Val *dbv = lookup(it, sc, n);
        db_tx(it, n, dbv, 0);
        Status st = exec_block(it, sc, n->b);
        db_tx(it, n, dbv, 1);
        return st;
    }
    case N_STRUCT: case N_FUNC: return ST_OK; /* sudah di-hoist */
    default: rt_fail(it, n, "MORC-R005", "pernyataan '%s' belum diimplementasikan pada runtime ini", node_kind_name(n->kind));
    }
}

static Status exec_block(I *it, Scope *parent, const Node *block) {
    Scope *sc = scope_new(it, parent);
    for (size_t k = 0; k < block->kids.n; k++) {
        Status st = exec_stmt(it, sc, block->kids.v[k]);
        if (st != ST_OK) return st;
    }
    return ST_OK;
}

int interp_run(const Node *prog, MorcDiagList *dl, FILE *out) {
    MorcArena ar = {0};
    I it;
    memset(&it, 0, sizeof it);
    it.ar = &ar;
    it.dl = dl;
    it.out = out;
    snprintf(it.profile, sizeof it.profile, "standard");
    volatile int rc = 0;
    if (setjmp(it.jb)) {
        rc = 1;
    } else {
        it.globals = scope_new(&it, NULL);
        for (size_t k = 0; k < prog->kids.n; k++) {
            const Node *n = prog->kids.v[k];
            if (n->kind == N_FUNC) nodevec_push(&ar, &it.funcs, (Node *)n);
            else if (n->kind == N_STRUCT) nodevec_push(&ar, &it.structs, (Node *)n);
            else if (n->kind == N_ENUM) nodevec_push(&ar, &it.enums, (Node *)n);
        }
        for (size_t k = 0; k < prog->kids.n; k++) {
            const Node *n = prog->kids.v[k];
            switch (n->kind) {
            case N_SECURITY: case N_ALLOW: case N_DENY: handle_directive(&it, n); break;
            case N_STATE: {
                Val *val = take_value(&it, n->a, eval(&it, it.globals, n->a));
                if (n->b) check_declared(&it, n->a, n->b, &val);
                Var *v = var_declare(&it, it.globals, n->text, val);
                v->type = n->b;
                break;
            }
            case N_COMPUTED: {
                Var *v = var_declare(&it, it.globals, n->text, nv(&it, V_UNSET));
                v->computed = 1;
                v->expr = n->a;
                break;
            }
            case N_FUNC: case N_STRUCT: break;
            case N_ENUM: break;
            case N_TRAIT: case N_IMPL:
                rt_fail(&it, n, "MORC-R005", "deklarasi '%s' belum diimplementasikan pada runtime ini (M2)", node_kind_name(n->kind));
            case N_DATABASE: {
                Val *path = eval(&it, it.globals, n->a);
                Val *dbv = db_open(&it, n, path);
                var_declare(&it, it.globals, n->text, dbv);
                break;
            }
            case N_APP: case N_WINDOW:
                rt_fail(&it, n, "MORC-R005", "fitur '%s' belum diimplementasikan pada runtime ini (UI: M8)",
                        n->kind == N_APP ? "app" : "window");
            default: {
                Status st = exec_stmt(&it, it.globals, n);
                if (st == ST_GIVE) rt_fail(&it, n, "MORC-S003", "'give' di luar fungsi");
                if (st == ST_STOP || st == ST_SKIP)
                    rt_fail(&it, it.sig, "MORC-S006", "'%s' di luar loop", st == ST_STOP ? "stop" : "skip");
            }
            }
        }
    }
    db_close_all(&it);
    arena_free(&ar);
    return rc;
}
