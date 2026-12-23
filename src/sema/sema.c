#include "morc/sema.h"
#include "morc/util.h"
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

/* ---------- tipe ---------- */

typedef enum { TY_ANY, TY_NULL, TY_INT, TY_FLOAT, TY_BOOL, TY_STR, TY_ARR, TY_MAP, TY_TUPLE, TY_REC, TY_STRUCT, TY_ENUM, TY_OPT } TyK;
typedef struct Ty Ty;
struct Ty {
    TyK k;
    Ty *a, *b;
    Ty **items;
    const char **names;
    size_t n;
    const char *name;
};

static Ty T_ANY = {TY_ANY, 0, 0, 0, 0, 0, 0}, T_NULL = {TY_NULL, 0, 0, 0, 0, 0, 0}, T_INT = {TY_INT, 0, 0, 0, 0, 0, 0},
          T_FLOAT = {TY_FLOAT, 0, 0, 0, 0, 0, 0}, T_BOOL = {TY_BOOL, 0, 0, 0, 0, 0, 0}, T_STR = {TY_STR, 0, 0, 0, 0, 0, 0};

typedef struct SVar SVar;
struct SVar {
    const char *name;
    Ty *ty;
    int is_const, computed, assigned;
    SVar *next;
};
typedef struct SScope SScope;
struct SScope {
    SVar *vars;
    SScope *parent;
};

typedef struct {
    const Node *n;
    Ty **pt;
    Ty *declared, *ret, *acc;
    int state, has_acc;
} FnInfo;

typedef struct {
    MorcArena ar;
    MorcDiagList *dl;
    FnInfo *fns;
    size_t nfn;
    NodeVec structs, enums, windows, allow, deny;
    SScope *globals;
    char profile[16];
    int loop;
    int tx, tx_loop; /* di dalam blok transaction; kedalaman loop saat masuk */
    FnInfo *cur;
} S;

static void serr(S *s, const Node *n, const char *code, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    s->dl->cur = n->file;
    diag_addv(s->dl, code, MORC_ERROR, n->line, n->col, 1, NULL, fmt, ap);
    va_end(ap);
}

static Ty *ty_new(S *s, TyK k) {
    Ty *t = arena_alloc(&s->ar, sizeof *t);
    t->k = k;
    return t;
}
static Ty *ty_wrap(S *s, TyK k, Ty *a, Ty *b) {
    Ty *t = ty_new(s, k);
    t->a = a;
    t->b = b;
    return t;
}

static void ty_str(const Ty *t, char *buf, size_t n) {
    char x[160], y[160];
    switch (t->k) {
    case TY_ANY: snprintf(buf, n, "Any"); break;
    case TY_NULL: snprintf(buf, n, "null"); break;
    case TY_INT: snprintf(buf, n, "Int"); break;
    case TY_FLOAT: snprintf(buf, n, "Float"); break;
    case TY_BOOL: snprintf(buf, n, "Bool"); break;
    case TY_STR: snprintf(buf, n, "String"); break;
    case TY_ARR: ty_str(t->a, x, sizeof x); snprintf(buf, n, "Array<%.60s>", x); break;
    case TY_MAP: ty_str(t->a, x, sizeof x); ty_str(t->b, y, sizeof y); snprintf(buf, n, "Map<%.60s, %.60s>", x, y); break;
    case TY_OPT: ty_str(t->a, x, sizeof x); snprintf(buf, n, "%.150s?", x); break;
    case TY_STRUCT: case TY_ENUM: snprintf(buf, n, "%s", t->name); break;
    case TY_TUPLE: {
        size_t o = (size_t)snprintf(buf, n, "(");
        for (size_t i = 0; i < t->n && o < n; i++) {
            ty_str(t->items[i], x, sizeof x);
            o += (size_t)snprintf(buf + o, n - o, "%s%.60s", i ? ", " : "", x);
        }
        if (o < n) snprintf(buf + o, n - o, ")");
        break;
    }
    case TY_REC: {
        size_t o = (size_t)snprintf(buf, n, "{");
        for (size_t i = 0; i < t->n && o < n; i++) {
            ty_str(t->items[i], x, sizeof x);
            o += (size_t)snprintf(buf + o, n - o, "%s%.30s: %.60s", i ? ", " : "", t->names[i], x);
        }
        if (o < n) snprintf(buf + o, n - o, "}");
        break;
    }
    }
}

static int is_num(const Ty *t) { return t->k == TY_INT || t->k == TY_FLOAT; }

static int ty_eq(const Ty *a, const Ty *b) {
    if (a->k == TY_ANY || b->k == TY_ANY) return 1;
    if (a->k != b->k) return 0;
    switch (a->k) {
    case TY_ARR: case TY_OPT: return ty_eq(a->a, b->a);
    case TY_MAP: return ty_eq(a->a, b->a) && ty_eq(a->b, b->b);
    case TY_STRUCT: case TY_ENUM: return !strcmp(a->name, b->name);
    case TY_TUPLE: case TY_REC:
        if (a->n != b->n) return 0;
        for (size_t i = 0; i < a->n; i++) if (!ty_eq(a->items[i], b->items[i])) return 0;
        return 1;
    default: return 1;
    }
}

static int assignable(const Ty *to, const Ty *from) {
    if (to->k == TY_ANY || from->k == TY_ANY) return 1;
    switch (to->k) {
    case TY_OPT:
        if (from->k == TY_NULL) return 1;
        if (from->k == TY_OPT) return assignable(to->a, from->a);
        return assignable(to->a, from);
    case TY_FLOAT: return from->k == TY_FLOAT || from->k == TY_INT;
    case TY_ARR: return from->k == TY_ARR && assignable(to->a, from->a);
    case TY_MAP: return from->k == TY_MAP && assignable(to->a, from->a) && assignable(to->b, from->b);
    case TY_TUPLE:
        if (from->k != TY_TUPLE || from->n != to->n) return 0;
        for (size_t i = 0; i < to->n; i++) if (!assignable(to->items[i], from->items[i])) return 0;
        return 1;
    case TY_REC:
        if (from->k != TY_REC || from->n != to->n) return 0;
        for (size_t i = 0; i < to->n; i++) {
            size_t j;
            for (j = 0; j < from->n; j++) if (!strcmp(to->names[i], from->names[j])) break;
            if (j == from->n || !assignable(to->items[i], from->items[j])) return 0;
        }
        return 1;
    case TY_STRUCT: return from->k == TY_STRUCT && !strcmp(to->name, from->name);
    case TY_ENUM: return from->k == TY_ENUM && !strcmp(to->name, from->name);
    default: return from->k == to->k;
    }
}

/* Laporkan bila `from` tidak dapat ditetapkan ke `to`. Mengembalikan 1 bila ok. */
static int check_assign(S *s, const Node *at, const Ty *to, const Ty *from, const char *what) {
    if (assignable(to, from)) return 1;
    char a[160], b[160];
    ty_str(to, a, sizeof a);
    ty_str(from, b, sizeof b);
    if (from->k == TY_NULL) serr(s, at, "MORC-T003", "%s: null hanya sah untuk tipe Option, bukan %s (tulis %s?)", what, a, a);
    else serr(s, at, "MORC-T001", "%s: diharapkan %s, ditemukan %s", what, a, b);
    return 0;
}

static const Node *find_struct(S *s, const char *name) {
    for (size_t k = 0; k < s->structs.n; k++)
        if (!strcmp(s->structs.v[k]->text, name)) return s->structs.v[k];
    return NULL;
}

static const Node *find_enum(S *s, const char *name) {
    for (size_t k = 0; k < s->enums.n; k++)
        if (!strcmp(s->enums.v[k]->text, name)) return s->enums.v[k];
    return NULL;
}

static Ty *ty_from_node(S *s, const Node *t) {
    if (t->flags & F_BORROW) return ty_from_node(s, t->a);
    Ty *r;
    const char *nm = t->text;
    if (!strcmp(nm, "Int") || !strcmp(nm, "Byte")) r = &T_INT;
    else if (!strcmp(nm, "Float")) r = &T_FLOAT;
    else if (!strcmp(nm, "Bool")) r = &T_BOOL;
    else if (!strcmp(nm, "String")) r = &T_STR;
    else if (!strcmp(nm, "Array")) r = ty_wrap(s, TY_ARR, t->kids.n ? ty_from_node(s, t->kids.v[0]) : &T_ANY, NULL);
    else if (!strcmp(nm, "Map"))
        r = ty_wrap(s, TY_MAP, t->kids.n > 0 ? ty_from_node(s, t->kids.v[0]) : &T_ANY, t->kids.n > 1 ? ty_from_node(s, t->kids.v[1]) : &T_ANY);
    else if (!strcmp(nm, "Option")) r = ty_wrap(s, TY_OPT, t->kids.n ? ty_from_node(s, t->kids.v[0]) : &T_ANY, NULL);
    else if (!strcmp(nm, "Tuple")) {
        r = ty_new(s, TY_TUPLE);
        r->n = t->kids.n;
        r->items = arena_alloc(&s->ar, (r->n + 1) * sizeof *r->items);
        for (size_t i = 0; i < r->n; i++) r->items[i] = ty_from_node(s, t->kids.v[i]);
    } else if (find_struct(s, nm)) {
        r = ty_new(s, TY_STRUCT);
        r->name = nm;
    } else if (find_enum(s, nm)) {
        r = ty_new(s, TY_ENUM);
        r->name = nm;
    } else r = &T_ANY; /* Result, generik, tipe yang belum dimodelkan */
    if ((t->flags & F_OPTIONAL) && r->k != TY_ANY) r = ty_wrap(s, TY_OPT, r, NULL);
    return r;
}

/* ---------- lingkup ---------- */

static SScope *scope_new(S *s, SScope *parent) {
    SScope *sc = arena_alloc(&s->ar, sizeof *sc);
    sc->parent = parent;
    return sc;
}
static SVar *var_find(SScope *sc, const char *name) {
    for (; sc; sc = sc->parent)
        for (SVar *v = sc->vars; v; v = v->next)
            if (!strcmp(v->name, name)) return v;
    return NULL;
}
static SVar *var_declare(S *s, SScope *sc, const char *name, Ty *ty, int assigned) {
    SVar *v = arena_alloc(&s->ar, sizeof *v);
    v->name = name;
    v->ty = ty;
    v->assigned = assigned;
    v->next = sc->vars;
    sc->vars = v;
    return v;
}

static FnInfo *find_fn(S *s, const char *name) {
    for (size_t k = 0; k < s->nfn; k++)
        if (!strcmp(s->fns[k].n->text, name)) return &s->fns[k];
    return NULL;
}

static Ty *infer(S *s, SScope *sc, const Node *n);
static void stmt(S *s, SScope *sc, const Node *n);
static void block(S *s, SScope *parent, const Node *b);
static void analyze_fn(S *s, FnInfo *fi);

/* ---------- izin statis ---------- */

static int perm_covers(const char *granted, const char *want) {
    size_t n = strlen(granted);
    return strncmp(granted, want, n) == 0 && (want[n] == '\0' || want[n] == '.');
}

static void perm_check(S *s, const Node *at, const char *perm) {
    for (size_t k = 0; k < s->deny.n; k++)
        if (perm_covers(s->deny.v[k]->text, perm)) {
            serr(s, at, "MORC-X001", "izin '%s' ditolak oleh 'deny %s'", perm, s->deny.v[k]->text);
            return;
        }
    int dd = !strcmp(s->profile, "strict") || !strcmp(s->profile, "server") || !strcmp(s->profile, "mobile");
    if (!dd) return;
    for (size_t k = 0; k < s->allow.n; k++)
        if (perm_covers(s->allow.v[k]->text, perm)) return;
    serr(s, at, "MORC-X001", "izin '%s' tidak diberikan pada profil '%s' (tambahkan 'allow %s')", perm, s->profile, perm);
}

/* ---------- ekspresi ---------- */

static Ty *unify(S *s, Ty *a, Ty *b) {
    if (a->k == TY_ANY || b->k == TY_ANY) return &T_ANY;
    if (ty_eq(a, b)) return a;
    if (is_num(a) && is_num(b)) return &T_FLOAT;
    if (a->k == TY_NULL) return ty_wrap(s, TY_OPT, b, NULL);
    if (b->k == TY_NULL) return ty_wrap(s, TY_OPT, a, NULL);
    return NULL;
}

static Ty *strip_opt(Ty *t) { return t->k == TY_OPT ? t->a : t; }

static void op_error(S *s, const Node *n, const char *op, Ty *l, Ty *r) {
    char a[160], b[160];
    ty_str(l, a, sizeof a);
    if (r) {
        ty_str(r, b, sizeof b);
        serr(s, n, "MORC-T002", "operator '%s' tidak didefinisikan untuk %s dan %s%s", op, a, b,
             (l->k == TY_OPT || r->k == TY_OPT) ? " (nilai Option: gunakan '?" "?' atau periksa '!= null' dulu)" : "");
    } else {
        serr(s, n, "MORC-T002", "operator '%s' tidak didefinisikan untuk %s", op, a);
    }
}

static Ty *infer_binary(S *s, SScope *sc, const Node *n) {
    const char *op = n->text;
    Ty *l = infer(s, sc, n->a), *r = infer(s, sc, n->b);
    if (!strcmp(op, "and") || !strcmp(op, "or")) {
        if ((l->k != TY_BOOL && l->k != TY_ANY) || (r->k != TY_BOOL && r->k != TY_ANY)) {
            char a[160];
            ty_str(l->k != TY_BOOL && l->k != TY_ANY ? l : r, a, sizeof a);
            serr(s, n, "MORC-T001", "operand '%s' harus Bool, ditemukan %s", op, a);
        }
        return &T_BOOL;
    }
    if (!strcmp(op, "??")) {
        if (l->k == TY_OPT) {
            if (!assignable(l->a, r) && r->k != TY_NULL) {
                char a[160], b[160];
                ty_str(l->a, a, sizeof a);
                ty_str(r, b, sizeof b);
                serr(s, n->b, "MORC-T001", "nilai cadangan '?" "?' harus %s, ditemukan %s", a, b);
            }
            return l->a;
        }
        if (l->k == TY_NULL) return r;
        return l;
    }
    if (!strcmp(op, "==") || !strcmp(op, "!=")) {
        Ty *a = strip_opt(l), *b = strip_opt(r);
        if (l->k == TY_NULL || r->k == TY_NULL || a->k == TY_ANY || b->k == TY_ANY) return &T_BOOL;
        if (is_num(a) && is_num(b)) return &T_BOOL;
        if (!ty_eq(a, b)) op_error(s, n, op, l, r);
        return &T_BOOL;
    }
    if (!strcmp(op, "<") || !strcmp(op, "<=") || !strcmp(op, ">") || !strcmp(op, ">=")) {
        if (l->k == TY_ANY || r->k == TY_ANY) return &T_BOOL;
        if (!((is_num(l) && is_num(r)) || (l->k == TY_STR && r->k == TY_STR))) op_error(s, n, op, l, r);
        return &T_BOOL;
    }
    /* aritmetika */
    if (l->k == TY_ANY || r->k == TY_ANY) {
        if ((l->k == TY_ANY || is_num(l) || l->k == TY_STR) && (r->k == TY_ANY || is_num(r) || r->k == TY_STR)) return &T_ANY;
        op_error(s, n, op, l, r);
        return &T_ANY;
    }
    if (!strcmp(op, "+") && l->k == TY_STR && r->k == TY_STR) return &T_STR;
    if (is_num(l) && is_num(r)) {
        if (!strcmp(op, "/")) return &T_FLOAT;
        return (l->k == TY_FLOAT || r->k == TY_FLOAT) ? &T_FLOAT : &T_INT;
    }
    op_error(s, n, op, l, r);
    return &T_ANY;
}

static void need_bool(S *s, const Node *at, Ty *t, const char *what) {
    if (t->k != TY_BOOL && t->k != TY_ANY) {
        char a[160];
        ty_str(t, a, sizeof a);
        serr(s, at, "MORC-T001", "%s harus Bool, ditemukan %s", what, a);
    }
}

/* petakan argumen ke parameter; mengembalikan 0 bila ada kesalahan (sudah dilaporkan) */
static int map_args(S *s, const Node *call, const char *who, size_t np, const Node *const *pnodes, const Node *pnode_owner, int *idx) {
    (void)pnode_owner;
    if (call->kids.n != np) {
        serr(s, call, "MORC-S004", "%s butuh %zu argumen, diberi %zu", who, np, call->kids.n);
        return 0;
    }
    for (size_t k = 0; k < np; k++) {
        const Node *arg = call->kids.v[k];
        idx[k] = (int)k;
        if (arg->text) {
            idx[k] = -1;
            for (size_t j = 0; j < np; j++) if (!strcmp(pnodes[j]->text, arg->text)) idx[k] = (int)j;
            if (idx[k] < 0) {
                serr(s, call, "MORC-S004", "%s tidak punya parameter/field '%s'", who, arg->text);
                return 0;
            }
        }
    }
    return 1;
}

/* Konstruksi varian enum: Enum.Varian atau Enum.Varian(args). `call` = node CALL (atau NULL untuk varian tanpa data). */
static Ty *infer_variant(S *s, SScope *sc, const Node *at, const Node *ed, const char *vname, const Node *call) {
    Ty *et = ty_new(s, TY_ENUM);
    et->name = ed->text;
    const Node *var = NULL;
    for (size_t k = 0; k < ed->kids.n; k++) if (!strcmp(ed->kids.v[k]->text, vname)) var = ed->kids.v[k];
    size_t na = call ? call->kids.n : 0;
    for (size_t k = 0; k < na; k++) infer(s, sc, call->kids.v[k]->a);
    if (!var) {
        serr(s, at, "MORC-S001", "enum '%s' tidak punya varian '%s'", ed->text, vname);
        return et;
    }
    if (na != var->kids.n) {
        serr(s, at, "MORC-S004", "varian '%s.%s' butuh %zu argumen, diberi %zu", ed->text, vname, var->kids.n, na);
        return et;
    }
    for (size_t k = 0; k < na; k++) {
        if (call->kids.v[k]->text) { serr(s, at, "MORC-S004", "varian enum tidak menerima argumen bernama"); continue; }
        check_assign(s, call->kids.v[k]->a, ty_from_node(s, var->kids.v[k]), infer(s, sc, call->kids.v[k]->a), "payload varian");
    }
    return et;
}

static Ty *infer_call(S *s, SScope *sc, const Node *n) {
    const Node *callee = n->a;
    if (callee->kind == N_MEMBER && callee->a->kind == N_IDENT && !strcmp(callee->a->text, "fs") && !var_find(sc, "fs")) {
        for (size_t k = 0; k < n->kids.n; k++) infer(s, sc, n->kids.v[k]->a);
        if (strcmp(callee->text, "read")) {
            serr(s, n, "MORC-S001", "fs.%s tidak terdefinisi", callee->text);
            return &T_ANY;
        }
        if (n->kids.n != 1) {
            serr(s, n, "MORC-S004", "fs.read butuh 1 argumen, diberi %zu", n->kids.n);
            return &T_STR;
        }
        Ty *a = infer(s, sc, n->kids.v[0]->a);
        if (a->k != TY_STR && a->k != TY_ANY) serr(s, n->kids.v[0]->a, "MORC-T001", "fs.read butuh String");
        perm_check(s, n, "filesystem.read");
        return &T_STR;
    }
    if (callee->kind == N_MEMBER && callee->a->kind == N_IDENT && !var_find(sc, callee->a->text)) {
        const Node *ed = find_enum(s, callee->a->text);
        if (ed) return infer_variant(s, sc, n, ed, callee->text, n);
    }
    if (callee->kind != N_IDENT) {
        infer(s, sc, callee);
        serr(s, n, "MORC-T002", "ekspresi ini tidak dapat dipanggil");
        return &T_ANY;
    }
    const char *name = callee->text;
    Ty **at = arena_alloc(&s->ar, (n->kids.n + 1) * sizeof *at);
    for (size_t k = 0; k < n->kids.n; k++) at[k] = infer(s, sc, n->kids.v[k]->a);

    FnInfo *fi = find_fn(s, name);
    if (fi) {
        size_t np = fi->n->kids.n;
        int *idx = arena_alloc(&s->ar, (np + 1) * sizeof *idx);
        if (!map_args(s, n, name, np, (const Node *const *)fi->n->kids.v, fi->n, idx)) return &T_ANY;
        for (size_t k = 0; k < np; k++) check_assign(s, n->kids.v[k]->a, fi->pt[idx[k]], at[k], "argumen");
        if (fi->state == 0) analyze_fn(s, fi);
        if (fi->declared) return fi->declared;
        return fi->state == 2 ? fi->ret : &T_ANY;
    }
    const Node *st = find_struct(s, name);
    if (st) {
        size_t nf = st->kids.n;
        int *idx = arena_alloc(&s->ar, (nf + 1) * sizeof *idx);
        if (map_args(s, n, name, nf, (const Node *const *)st->kids.v, st, idx))
            for (size_t k = 0; k < nf; k++)
                check_assign(s, n->kids.v[k]->a, ty_from_node(s, st->kids.v[idx[k]]->a), at[k], "field");
        Ty *t = ty_new(s, TY_STRUCT);
        t->name = st->text;
        return t;
    }
    /* builtin */
    size_t na = n->kids.n;
    if (!strcmp(name, "len")) {
        if (na != 1) { serr(s, n, "MORC-S004", "len butuh 1 argumen, diberi %zu", na); return &T_INT; }
        TyK k = at[0]->k;
        if (k != TY_STR && k != TY_ARR && k != TY_MAP && k != TY_TUPLE && k != TY_ANY) {
            char a[160];
            ty_str(at[0], a, sizeof a);
            serr(s, n->kids.v[0]->a, "MORC-T001", "len() tidak berlaku untuk %s", a);
        }
        return &T_INT;
    }
    if (!strcmp(name, "push")) {
        if (na != 2) { serr(s, n, "MORC-S004", "push butuh 2 argumen, diberi %zu", na); return &T_NULL; }
        if (at[0]->k == TY_ARR) check_assign(s, n->kids.v[1]->a, at[0]->a, at[1], "elemen push");
        else if (at[0]->k != TY_ANY) serr(s, n->kids.v[0]->a, "MORC-T001", "push() butuh Array");
        return &T_NULL;
    }
    if (!strcmp(name, "range")) {
        if (na != 2) { serr(s, n, "MORC-S004", "range butuh 2 argumen, diberi %zu", na); return ty_wrap(s, TY_ARR, &T_INT, NULL); }
        for (size_t k = 0; k < 2; k++)
            if (at[k]->k != TY_INT && at[k]->k != TY_ANY) serr(s, n->kids.v[k]->a, "MORC-T001", "range() butuh dua Int");
        return ty_wrap(s, TY_ARR, &T_INT, NULL);
    }
    if (!strcmp(name, "to_string") || !strcmp(name, "to_float") || !strcmp(name, "to_int")) {
        if (na != 1) serr(s, n, "MORC-S004", "%s butuh 1 argumen, diberi %zu", name, na);
        return name[3] == 's' ? &T_STR : name[3] == 'f' ? &T_FLOAT : &T_INT;
    }
    serr(s, callee, "MORC-S001", "fungsi '%s' tidak terdefinisi", name);
    return &T_ANY;
}

static Ty *infer(S *s, SScope *sc, const Node *n) {
    switch (n->kind) {
    case N_INT: return &T_INT;
    case N_FLOAT: return &T_FLOAT;
    case N_BOOL: return &T_BOOL;
    case N_NULLLIT: return &T_NULL;
    case N_STR:
        for (size_t k = 0; k < n->kids.n; k++)
            if (n->kids.v[k]->kind == N_INTERP) infer(s, sc, n->kids.v[k]->a);
        return &T_STR;
    case N_IDENT: {
        SVar *v = var_find(sc, n->text);
        if (!v) {
            serr(s, n, "MORC-S001", "nama '%s' tidak terdefinisi", n->text);
            return &T_ANY;
        }
        if (!v->assigned) {
            serr(s, n, "MORC-S005", "variabel '%s' mungkin dipakai sebelum diberi nilai", n->text);
            v->assigned = 1;
        }
        return v->ty;
    }
    case N_BINARY: return infer_binary(s, sc, n);
    case N_UNARY: {
        Ty *t = infer(s, sc, n->a);
        if (n->text[0] == 'n') {
            need_bool(s, n->a, t, "operand 'not'");
            return &T_BOOL;
        }
        if (t->k == TY_ANY || is_num(t)) return t;
        op_error(s, n, "-", t, NULL);
        return &T_ANY;
    }
    case N_MOVE:
        if (n->a->kind != N_IDENT) serr(s, n, "MORC-T001", "'move' hanya berlaku untuk variabel");
        return infer(s, sc, n->a);
    case N_BORROW: return infer(s, sc, n->a);
    case N_CALL: return infer_call(s, sc, n);
    case N_MEMBER: {
        if (n->a->kind == N_IDENT && !var_find(sc, n->a->text)) {
            const Node *ed = find_enum(s, n->a->text);
            if (ed) return infer_variant(s, sc, n, ed, n->text, NULL);
        }
        Ty *b = infer(s, sc, n->a);
        if (b->k == TY_ANY) return &T_ANY;
        if (b->k == TY_REC) {
            for (size_t i = 0; i < b->n; i++) if (!strcmp(b->names[i], n->text)) return b->items[i];
        } else if (b->k == TY_STRUCT) {
            const Node *st = find_struct(s, b->name);
            if (st) for (size_t i = 0; i < st->kids.n; i++)
                if (!strcmp(st->kids.v[i]->text, n->text)) return ty_from_node(s, st->kids.v[i]->a);
        } else {
            char a[160];
            ty_str(b, a, sizeof a);
            serr(s, n, "MORC-T002", "akses anggota '.%s' tidak berlaku untuk %s%s", n->text, a,
                 b->k == TY_OPT ? " (nilai Option: periksa '!= null' atau pakai '?" "?' dulu)" : "");
            return &T_ANY;
        }
        char a[160];
        ty_str(b, a, sizeof a);
        serr(s, n, "MORC-S001", "tidak ada anggota '%s' pada %s", n->text, a);
        return &T_ANY;
    }
    case N_INDEX: {
        Ty *b = infer(s, sc, n->a), *ix = infer(s, sc, n->b);
        if (b->k == TY_ANY) return &T_ANY;
        if (b->k == TY_ARR || b->k == TY_TUPLE) {
            if (ix->k != TY_INT && ix->k != TY_ANY) {
                char a[160];
                ty_str(ix, a, sizeof a);
                serr(s, n->b, "MORC-T001", "indeks harus Int, ditemukan %s", a);
            }
            if (b->k == TY_ARR) return b->a;
            if (n->b->kind == N_INT) {
                long idx = atol(n->b->text);
                if (idx >= 0 && (size_t)idx < b->n) return b->items[idx];
            }
            return &T_ANY;
        }
        if (b->k == TY_MAP) {
            check_assign(s, n->b, b->a, ix, "kunci Map");
            return b->b;
        }
        char a[160];
        ty_str(b, a, sizeof a);
        serr(s, n, "MORC-T002", "operator indeks tidak berlaku untuk %s", a);
        return &T_ANY;
    }
    case N_TUPLE: {
        Ty *t = ty_new(s, TY_TUPLE);
        t->n = n->kids.n;
        t->items = arena_alloc(&s->ar, (t->n + 1) * sizeof *t->items);
        for (size_t k = 0; k < t->n; k++) t->items[k] = infer(s, sc, n->kids.v[k]);
        return t;
    }
    case N_ARRAY: {
        Ty *el = NULL;
        for (size_t k = 0; k < n->kids.n; k++) {
            Ty *t = infer(s, sc, n->kids.v[k]);
            if (!el) { el = t; continue; }
            Ty *u = unify(s, el, t);
            if (!u) {
                char a[160], b[160];
                ty_str(el, a, sizeof a);
                ty_str(t, b, sizeof b);
                serr(s, n->kids.v[k], "MORC-T001", "elemen Array harus bertipe sama: %s dan %s", a, b);
                u = &T_ANY;
            }
            el = u;
        }
        return ty_wrap(s, TY_ARR, el ? el : &T_ANY, NULL);
    }
    case N_RECORD: {
        Ty *t = ty_new(s, TY_REC);
        t->n = n->kids.n;
        t->items = arena_alloc(&s->ar, (t->n + 1) * sizeof *t->items);
        t->names = arena_alloc(&s->ar, (t->n + 1) * sizeof *t->names);
        for (size_t k = 0; k < t->n; k++) {
            const Node *p = n->kids.v[k];
            for (size_t j = 0; j < k; j++) if (!strcmp(t->names[j], p->text)) serr(s, p, "MORC-S002", "field '%s' duplikat", p->text);
            t->names[k] = p->text;
            t->items[k] = infer(s, sc, p->a);
        }
        return t;
    }
    case N_MAP: {
        Ty *kt = NULL, *vt = NULL;
        for (size_t k = 0; k < n->kids.n; k++) {
            const Node *p = n->kids.v[k];
            Ty *a = infer(s, sc, p->a), *b = infer(s, sc, p->b);
            Ty *ku = kt ? unify(s, kt, a) : a, *vu = vt ? unify(s, vt, b) : b;
            if (!ku) { serr(s, p->a, "MORC-T001", "kunci Map harus bertipe sama"); ku = &T_ANY; }
            if (!vu) { serr(s, p->b, "MORC-T001", "nilai Map harus bertipe sama"); vu = &T_ANY; }
            kt = ku;
            vt = vu;
        }
        return ty_wrap(s, TY_MAP, kt ? kt : &T_ANY, vt ? vt : &T_ANY);
    }
    case N_EMPTYBRACE: return ty_wrap(s, TY_MAP, &T_ANY, &T_ANY);
    case N_SQL: {
        SVar *dv = var_find(sc, n->text);
        if (!dv) serr(s, n, "MORC-S001", "database '%s' tidak terdefinisi (deklarasikan: database %s = connect \"file.db\")", n->text, n->text);
        else if (!dv->assigned) serr(s, n, "MORC-S005", "database '%s' dipakai sebelum diberi nilai", n->text);
        for (size_t k = 0; k < n->kids.n; k++) {
            const Node *pm = n->kids.v[k];
            if (!var_find(sc, pm->text))
                serr(s, pm, "MORC-D002", "parameter SQL ':%s' tidak terikat: tidak ada variabel bernama '%s'", pm->text2, pm->text2);
            else infer(s, sc, pm);
        }
        return &T_ANY; /* SELECT = Array<record>, DML = Int (jumlah baris) */
    }
    default: return &T_ANY;
    }
}

/* ---------- pernyataan ---------- */

typedef struct { SVar **v; size_t n; } Unset;

static Unset snapshot_unset(S *s, SScope *sc) {
    Unset u = {NULL, 0};
    size_t cnt = 0;
    for (SScope *p = sc; p; p = p->parent) for (SVar *v = p->vars; v; v = v->next) if (!v->assigned) cnt++;
    u.v = arena_alloc(&s->ar, (cnt + 1) * sizeof *u.v);
    for (SScope *p = sc; p; p = p->parent) for (SVar *v = p->vars; v; v = v->next) if (!v->assigned) u.v[u.n++] = v;
    return u;
}

static void declare_new(S *s, SScope *sc, const Node *at, const char *name, Ty *ty, int assigned, int is_const) {
    if (find_fn(s, name) || find_struct(s, name) || find_enum(s, name)) {
        serr(s, at, "MORC-S002", "nama '%s' sudah dipakai oleh fungsi atau struct", name);
        return;
    }
    if (ty->k == TY_NULL) ty = ty_wrap(s, TY_OPT, &T_ANY, NULL);
    SVar *v = var_declare(s, sc, name, ty, assigned);
    v->is_const = is_const;
}

static void assign_stmt(S *s, SScope *sc, const Node *n) {
    const Node *t = n->a;
    if (t->kind == N_IDENT) {
        Ty *ann = n->b ? ty_from_node(s, n->b) : NULL;
        if (!n->c) {
            declare_new(s, sc, t, t->text, ann, 0, 0);
            return;
        }
        Ty *vt = infer(s, sc, n->c);
        SVar *var = var_find(sc, t->text);
        if (var && !n->b && !(n->flags & F_CONST)) {
            if (var->is_const) { serr(s, t, "MORC-S009", "'%s' adalah const dan tidak dapat diubah", var->name); return; }
            if (var->computed) { serr(s, t, "MORC-S007", "'%s' adalah computed; ubah state sumbernya", var->name); return; }
            if (!assignable(var->ty, vt)) {
                char a[160], b[160];
                ty_str(var->ty, a, sizeof a);
                ty_str(vt, b, sizeof b);
                if (vt->k == TY_NULL) serr(s, t, "MORC-T003", "null hanya sah untuk tipe Option; '%s' bertipe %s", var->name, a);
                else serr(s, t, "MORC-T001", "tipe '%s' tidak boleh berubah (dari %s ke %s)", var->name, a, b);
            }
            var->assigned = 1;
            return;
        }
        if (ann) check_assign(s, n->c, ann, vt, "nilai awal");
        declare_new(s, sc, t, t->text, ann ? ann : vt, 1, (n->flags & F_CONST) != 0);
        return;
    }
    Ty *vt = infer(s, sc, n->c);
    if (t->kind == N_MEMBER) {
        Ty *ft = infer(s, sc, t);
        check_assign(s, n->c, ft, vt, "assignment anggota");
    } else if (t->kind == N_INDEX) {
        Ty *et = infer(s, sc, t);
        check_assign(s, n->c, et, vt, "assignment elemen");
    }
}

static void block(S *s, SScope *parent, const Node *b) {
    SScope *sc = scope_new(s, parent);
    for (size_t k = 0; k < b->kids.n; k++) stmt(s, sc, b->kids.v[k]);
}

static void loop_body(S *s, SScope *sc, const Node *b) {
    Unset u = snapshot_unset(s, sc);
    s->loop++;
    block(s, sc, b);
    s->loop--;
    for (size_t i = 0; i < u.n; i++) u.v[i]->assigned = 0; /* loop mungkin tidak berjalan */
}

static int irrefutable(const Node *pat) { return pat->kind == N_PATTERN && !strchr(pat->text, '.'); }

static void check_pattern(S *s, SScope *as, const Node *pat, Ty *subj) {
    if (pat->kind != N_PATTERN) {
        Ty *pt = infer(s, as, pat);
        if (!assignable(subj, pt) && !assignable(pt, subj)) {
            char a[160], b[160];
            ty_str(subj, a, sizeof a);
            ty_str(pt, b, sizeof b);
            serr(s, pat, "MORC-T001", "pola bertipe %s tidak cocok dengan nilai bertipe %s", b, a);
        }
        return;
    }
    const char *dot = strrchr(pat->text, '.');
    if (!dot) {
        if (strcmp(pat->text, "_")) var_declare(s, as, pat->text, subj, 1);
        return;
    }
    char ename[256];
    size_t el = (size_t)(dot - pat->text);
    if (el >= sizeof ename) el = sizeof ename - 1;
    memcpy(ename, pat->text, el);
    ename[el] = '\0';
    const Node *ed = find_enum(s, ename);
    if (!ed) {
        serr(s, pat, "MORC-S001", "enum '%s' tidak terdefinisi", ename);
        for (size_t k = 0; k < pat->kids.n; k++) check_pattern(s, as, pat->kids.v[k], &T_ANY);
        return;
    }
    const Node *var = NULL;
    for (size_t k = 0; k < ed->kids.n; k++) if (!strcmp(ed->kids.v[k]->text, dot + 1)) var = ed->kids.v[k];
    if (!var) {
        serr(s, pat, "MORC-S001", "enum '%s' tidak punya varian '%s'", ename, dot + 1);
        return;
    }
    if (subj->k != TY_ANY && !(subj->k == TY_ENUM && !strcmp(subj->name, ed->text))) {
        char a[160];
        ty_str(subj, a, sizeof a);
        serr(s, pat, "MORC-T001", "pola varian '%s' tidak cocok dengan nilai bertipe %s", pat->text, a);
    }
    if (pat->kids.n != var->kids.n) {
        serr(s, pat, "MORC-S004", "varian '%s' butuh %zu sub-pola, diberi %zu", pat->text, var->kids.n, pat->kids.n);
        for (size_t k = 0; k < pat->kids.n; k++) check_pattern(s, as, pat->kids.v[k], &T_ANY);
        return;
    }
    for (size_t k = 0; k < pat->kids.n; k++) check_pattern(s, as, pat->kids.v[k], ty_from_node(s, var->kids.v[k]));
}

static void check_exhaustive(S *s, const Node *match, Ty *subj) {
    if (subj->k != TY_ENUM) return;
    const Node *ed = find_enum(s, subj->name);
    if (!ed) return;
    char *covered = arena_alloc(&s->ar, ed->kids.n + 1);
    for (size_t k = 0; k < match->kids.n; k++) {
        const Node *pat = match->kids.v[k]->a;
        if (irrefutable(pat)) return; /* catch-all: nama pengikat atau _ */
        if (pat->kind != N_PATTERN) continue;
        const char *dot = strrchr(pat->text, '.');
        int all_irref = 1;
        for (size_t j = 0; j < pat->kids.n; j++) if (!irrefutable(pat->kids.v[j])) all_irref = 0;
        if (!all_irref) continue; /* sub-pola dapat gagal: tidak menutup seluruh varian */
        for (size_t v = 0; v < ed->kids.n; v++) if (!strcmp(ed->kids.v[v]->text, dot + 1)) covered[v] = 1;
    }
    for (size_t v = 0; v < ed->kids.n; v++)
        if (!covered[v]) {
            serr(s, match, "MORC-T006", "match tidak lengkap: varian '%s.%s' tidak ditangani (tambahkan 'case %s.%s' atau 'case _')",
                 ed->text, ed->kids.v[v]->text, ed->text, ed->kids.v[v]->text);
            return;
        }
}

static void stmt(S *s, SScope *sc, const Node *n) {
    switch (n->kind) {
    case N_SHOW: infer(s, sc, n->a); break;
    case N_ASSIGN: assign_stmt(s, sc, n); break;
    case N_EXPRSTMT: infer(s, sc, n->a); break;
    case N_GIVE: {
        if (s->tx) serr(s, n, "MORC-S014", "'give' tidak boleh keluar dari blok transaction");
        if (!s->cur) {
            if (n->a) infer(s, sc, n->a);
            serr(s, n, "MORC-S003", "'give' di luar fungsi");
            break;
        }
        Ty *t = n->a ? infer(s, sc, n->a) : &T_NULL;
        FnInfo *fi = s->cur;
        if (fi->declared) check_assign(s, n->a ? n->a : n, fi->declared, t, "nilai give");
        else if (!fi->has_acc) { fi->acc = t; fi->has_acc = 1; }
        else {
            Ty *u = unify(s, fi->acc, t);
            fi->acc = u ? u : &T_ANY;
        }
        break;
    }
    case N_REQUIRE: need_bool(s, n->a, infer(s, sc, n->a), "prasyarat"); break;
    case N_ENSURE: break; /* dianalisis oleh analyze_fn dengan 'result' */
    case N_STOP: case N_SKIP:
        if (!s->loop) serr(s, n, "MORC-S006", "'%s' di luar loop", n->kind == N_STOP ? "stop" : "skip");
        else if (s->tx && s->loop <= s->tx_loop) serr(s, n, "MORC-S014", "'%s' tidak boleh keluar dari blok transaction", n->kind == N_STOP ? "stop" : "skip");
        break;
    case N_IF: {
        need_bool(s, n->a, infer(s, sc, n->a), "kondisi 'if'");
        /* penyempitan tipe: 'if x != null' / 'if x == null' pada variabel Option */
        SVar *nvar = NULL;
        int is_ne = 0;
        Ty *saved_ty = NULL;
        if (n->a->kind == N_BINARY && (!strcmp(n->a->text, "!=") || !strcmp(n->a->text, "=="))) {
            const Node *id = n->a->a->kind == N_IDENT && n->a->b->kind == N_NULLLIT ? n->a->a
                           : n->a->b->kind == N_IDENT && n->a->a->kind == N_NULLLIT ? n->a->b : NULL;
            SVar *v = id ? var_find(sc, id->text) : NULL;
            if (v && v->ty->k == TY_OPT) { nvar = v; is_ne = n->a->text[0] == '!'; saved_ty = v->ty; }
        }
        Unset u = snapshot_unset(s, sc);
        if (nvar && is_ne) nvar->ty = saved_ty->a;
        block(s, sc, n->b);
        if (nvar) nvar->ty = saved_ty;
        if (nvar && !is_ne) nvar->ty = saved_ty->a;
        char *after_then = arena_alloc(&s->ar, u.n + 1);
        for (size_t i = 0; i < u.n; i++) { after_then[i] = (char)u.v[i]->assigned; u.v[i]->assigned = 0; }
        if (n->c) {
            if (n->c->kind == N_IF) stmt(s, sc, n->c);
            else block(s, sc, n->c);
        }
        if (nvar) nvar->ty = saved_ty;
        for (size_t i = 0; i < u.n; i++) u.v[i]->assigned = n->c ? (after_then[i] && u.v[i]->assigned) : 0;
        break;
    }
    case N_REPEAT: {
        Ty *t = infer(s, sc, n->a);
        if (t->k != TY_INT && t->k != TY_ANY) serr(s, n->a, "MORC-T001", "jumlah 'repeat' harus Int");
        loop_body(s, sc, n->b);
        break;
    }
    case N_WHILE:
        need_bool(s, n->a, infer(s, sc, n->a), "kondisi 'while'");
        loop_body(s, sc, n->b);
        break;
    case N_FOR: {
        Ty *it = infer(s, sc, n->a), *el = &T_ANY;
        if (it->k == TY_ARR) el = it->a;
        else if (it->k == TY_MAP) el = it->a;
        else if (it->k != TY_ANY && it->k != TY_TUPLE) {
            char a[160];
            ty_str(it, a, sizeof a);
            serr(s, n->a, "MORC-T001", "'for' butuh Array, Tuple, atau Map; ditemukan %s", a);
        }
        SScope *ls = scope_new(s, sc);
        var_declare(s, ls, n->text, el, 1);
        loop_body(s, ls, n->b);
        break;
    }
    case N_MATCH: {
        Ty *subj = infer(s, sc, n->a);
        Unset u = snapshot_unset(s, sc);
        for (size_t k = 0; k < n->kids.n; k++) {
            const Node *arm = n->kids.v[k], *pat = arm->a;
            SScope *as = scope_new(s, sc);
            check_pattern(s, as, pat, subj);
            block(s, as, arm->b);
        }
        check_exhaustive(s, n, subj);
        for (size_t i = 0; i < u.n; i++) u.v[i]->assigned = 0;
        break;
    }
    case N_UNSAFE: block(s, sc, n->b); break;
    case N_RUN: {
        int ok = 0;
        for (size_t j = 0; j < s->windows.n; j++) if (!strcmp(s->windows.v[j]->text, n->text)) ok = 1;
        if (!ok) serr(s, n, "MORC-S001", "window '%s' tidak terdefinisi", n->text);
        break;
    }
    case N_TRANSACTION: {
        SVar *dv = var_find(sc, n->text);
        if (!dv) serr(s, n, "MORC-S001", "database '%s' tidak terdefinisi", n->text);
        int st = s->tx, sl = s->tx_loop;
        s->tx = 1;
        s->tx_loop = s->loop;
        block(s, sc, n->b);
        s->tx = st;
        s->tx_loop = sl;
        break;
    }
    default: break; /* deklarasi (func/struct/enum/...) ditangani terpisah */
    }
}

/* ---------- UI ---------- */

static const char *UI_PROPS_WINDOW[] = {"title", "size", NULL};
static const char *UI_PROPS_BOX[] = {"gap", "padding", "align", "width", NULL};

static int in_list(const char **l, const char *n) {
    for (; *l; l++) if (!strcmp(*l, n)) return 1;
    return 0;
}

static void ui_items(S *s, SScope *sc, const Node *block, int in_window);

static void ui_arg_count(S *s, const Node *n, size_t lo, size_t hi) {
    if (n->kids.n < lo || n->kids.n > hi) {
        if (lo == hi) serr(s, n, "MORC-S004", "widget '%s' butuh %zu argumen, diberi %zu", n->text, lo, n->kids.n);
        else serr(s, n, "MORC-S004", "widget '%s' butuh %zu sampai %zu argumen, diberi %zu", n->text, lo, hi, n->kids.n);
    }
}

static void ui_bound_var(S *s, SScope *sc, const Node *w, const char *kind) {
    if (w->kids.n == 0) return;
    const Node *a = w->kids.v[0];
    if (a->kind != N_IDENT) { serr(s, a, "MORC-S015", "argumen pertama '%s' harus nama variabel state (%s)", w->text, kind); return; }
    SVar *v = var_find(sc, a->text);
    if (!v) { serr(s, a, "MORC-S001", "nama '%s' tidak terdefinisi", a->text); return; }
    v->assigned = 1;
}

static void ui_node(S *s, SScope *sc, const Node *k, int in_window) {
    switch (k->kind) {
    case N_UIASSIGN:
        if (!in_list(in_window ? UI_PROPS_WINDOW : UI_PROPS_BOX, k->text))
            serr(s, k, "MORC-S015", "properti '%s' tidak dikenal pada %s", k->text, in_window ? "window (title, size)" : "layout (gap, padding, align, width)");
        else infer(s, sc, k->a);
        return;
    case N_WIDGET: {
        const char *w = k->text;
        for (size_t i = 0; i < k->kids.n; i++) {
            if ((!strcmp(w, "input") || !strcmp(w, "checkbox")) && i == 0) continue; /* dicek terpisah */
            infer(s, sc, k->kids.v[i]);
        }
        if (!strcmp(w, "column") || !strcmp(w, "row")) {
            ui_arg_count(s, k, 0, 0);
            ui_items(s, sc, k->b, 0);
        } else if (!strcmp(w, "text") || !strcmp(w, "heading")) {
            ui_arg_count(s, k, 1, 1);
            if (k->b) serr(s, k, "MORC-S015", "widget '%s' tidak punya badan", w);
        } else if (!strcmp(w, "button")) {
            ui_arg_count(s, k, 1, 1);
            if (k->b) block(s, sc, k->b); /* handler: pernyataan biasa, boleh mengubah state */
        } else if (!strcmp(w, "input")) {
            ui_arg_count(s, k, 1, 2);
            ui_bound_var(s, sc, k, "String");
        } else if (!strcmp(w, "checkbox")) {
            ui_arg_count(s, k, 2, 2);
            ui_bound_var(s, sc, k, "Bool");
        } else if (!strcmp(w, "spacer") || !strcmp(w, "divider")) {
            ui_arg_count(s, k, 0, 0);
        } else {
            serr(s, k, "MORC-S015", "widget '%s' tidak dikenal (tersedia: column, row, text, heading, button, input, checkbox, spacer, divider)", w);
        }
        return;
    }
    case N_IF:
        if (k->flags & F_UI) {
            need_bool(s, k->a, infer(s, sc, k->a), "kondisi 'if'");
            ui_items(s, sc, k->b, in_window);
            if (k->c) {
                if (k->c->kind == N_IF) ui_node(s, sc, k->c, in_window);
                else ui_items(s, sc, k->c, in_window);
            }
            return;
        }
        break;
    case N_FOR:
        if (k->flags & F_UI) {
            Ty *it = infer(s, sc, k->a), *el = &T_ANY;
            if (it->k == TY_ARR || it->k == TY_MAP) el = it->a;
            else if (it->k != TY_ANY && it->k != TY_TUPLE) serr(s, k->a, "MORC-T001", "'for' butuh Array, Tuple, atau Map");
            SScope *ls = scope_new(s, sc);
            var_declare(s, ls, k->text, el, 1);
            ui_items(s, ls, k->b, in_window);
            return;
        }
        break;
    default: break;
    }
    serr(s, k, "MORC-S015", "hanya widget, properti, 'if', dan 'for' yang boleh berada di dalam tampilan UI");
}

static void ui_items(S *s, SScope *sc, const Node *block, int in_window) {
    if (!block) return;
    SScope *bs = scope_new(s, sc);
    for (size_t i = 0; i < block->kids.n; i++) ui_node(s, bs, block->kids.v[i], in_window);
}

static void analyze_fn(S *s, FnInfo *fi) {
    FnInfo *saved = s->cur;
    int saved_loop = s->loop, saved_tx = s->tx;
    fi->state = 1;
    s->cur = fi;
    s->loop = 0;
    s->tx = 0;
    SScope *fs = scope_new(s, s->globals);
    for (size_t k = 0; k < fi->n->kids.n; k++) var_declare(s, fs, fi->n->kids.v[k]->text, fi->pt[k], 1);
    block(s, fs, fi->n->b);
    fi->ret = fi->declared ? fi->declared : (fi->has_acc ? fi->acc : &T_NULL);
    /* pascasyarat dengan 'result' */
    SScope *es = scope_new(s, fs);
    var_declare(s, es, "result", fi->declared ? fi->declared : (fi->has_acc ? fi->acc : &T_ANY), 1);
    for (size_t k = 0; k < fi->n->b->kids.n; k++) {
        const Node *st = fi->n->b->kids.v[k];
        if (st->kind == N_ENSURE) need_bool(s, st->a, infer(s, es, st->a), "pascasyarat");
    }
    fi->state = 2;
    s->cur = saved;
    s->loop = saved_loop;
    s->tx = saved_tx;
}

static int cmp_diag(const void *a, const void *b) {
    const MorcDiag *x = a, *y = b;
    if (x->line != y->line) return x->line - y->line;
    return x->col - y->col;
}

int sema_check(const Node *prog, MorcDiagList *dl) {
    S s;
    memset(&s, 0, sizeof s);
    s.dl = dl;
    snprintf(s.profile, sizeof s.profile, "standard");
    size_t first = dl->n;
    int before = diag_error_count(dl);

    /* pass 0: struct, fungsi, direktif */
    for (size_t k = 0; k < prog->kids.n; k++) {
        const Node *n = prog->kids.v[k];
        if (n->kind == N_STRUCT) {
            if (find_struct(&s, n->text)) serr(&s, n, "MORC-S002", "struct '%s' sudah didefinisikan", n->text);
            else nodevec_push(&s.ar, &s.structs, (Node *)n);
        }
    }
    for (size_t k = 0; k < prog->kids.n; k++) {
        const Node *n = prog->kids.v[k];
        if (n->kind != N_ENUM) continue;
        if (find_enum(&s, n->text) || find_struct(&s, n->text)) serr(&s, n, "MORC-S002", "enum '%s' sudah didefinisikan", n->text);
        else nodevec_push(&s.ar, &s.enums, (Node *)n);
    }
    for (size_t k = 0; k < prog->kids.n; k++) {
        const Node *n = prog->kids.v[k];
        if (n->kind != N_WINDOW) continue;
        int dup = 0;
        for (size_t j = 0; j < s.windows.n; j++) if (!strcmp(s.windows.v[j]->text, n->text)) dup = 1;
        if (dup) serr(&s, n, "MORC-S002", "window '%s' sudah didefinisikan", n->text);
        else nodevec_push(&s.ar, &s.windows, (Node *)n);
    }
    size_t nf = 0;
    for (size_t k = 0; k < prog->kids.n; k++) if (prog->kids.v[k]->kind == N_FUNC) nf++;
    s.fns = arena_alloc(&s.ar, (nf + 1) * sizeof *s.fns);
    for (size_t k = 0; k < prog->kids.n; k++) {
        const Node *n = prog->kids.v[k];
        if (n->kind != N_FUNC) continue;
        if (find_fn(&s, n->text) || find_struct(&s, n->text) || find_enum(&s, n->text)) {
            serr(&s, n, "MORC-S002", "nama '%s' sudah didefinisikan", n->text);
            continue;
        }
        FnInfo *fi = &s.fns[s.nfn++];
        fi->n = n;
        fi->pt = arena_alloc(&s.ar, (n->kids.n + 1) * sizeof *fi->pt);
        for (size_t i = 0; i < n->kids.n; i++) fi->pt[i] = n->kids.v[i]->a ? ty_from_node(&s, n->kids.v[i]->a) : &T_ANY;
        fi->declared = n->a ? ty_from_node(&s, n->a) : NULL;
    }
    for (size_t k = 0; k < prog->kids.n; k++) {
        const Node *n = prog->kids.v[k];
        if (n->kind == N_SECURITY) {
            if (!strcmp(n->text, "sandbox"))
                serr(&s, n, "MORC-X006", "isolasi 'sandbox' belum tersedia di platform ini; profil tidak dijalankan secara lebih lemah");
            else if (!strcmp(n->text, "custom"))
                serr(&s, n, "MORC-R005", "profil 'custom' belum diimplementasikan (format profil belum ditetapkan)");
            else snprintf(s.profile, sizeof s.profile, "%s", n->text);
        } else if (n->kind == N_ALLOW || n->kind == N_DENY) {
            NodeVec *mine = n->kind == N_ALLOW ? &s.allow : &s.deny, *other = n->kind == N_ALLOW ? &s.deny : &s.allow;
            for (size_t i = 0; i < other->n; i++)
                if (!strcmp(other->v[i]->text, n->text)) serr(&s, n, "MORC-X005", "'%s' dideklarasikan sebagai allow sekaligus deny", n->text);
            nodevec_push(&s.ar, mine, (Node *)n);
        }
    }

    /* pass 1: pernyataan top-level berurutan */
    s.globals = scope_new(&s, NULL);
    for (size_t k = 0; k < prog->kids.n; k++) {
        const Node *n = prog->kids.v[k];
        switch (n->kind) {
        case N_STATE: {
            Ty *t = infer(&s, s.globals, n->a);
            if (n->b) { Ty *ann = ty_from_node(&s, n->b); check_assign(&s, n->a, ann, t, "nilai awal state"); t = ann; }
            declare_new(&s, s.globals, n, n->text, t, 1, 0);
            break;
        }
        case N_COMPUTED: {
            Ty *t = infer(&s, s.globals, n->a);
            if (n->b) { Ty *ann = ty_from_node(&s, n->b); check_assign(&s, n->a, ann, t, "nilai computed"); t = ann; }
            declare_new(&s, s.globals, n, n->text, t, 1, 0);
            SVar *v = var_find(s.globals, n->text);
            if (v) v->computed = 1;
            break;
        }
        case N_DATABASE: {
            Ty *pt = infer(&s, s.globals, n->a);
            if (pt->k != TY_STR && pt->k != TY_ANY) serr(&s, n->a, "MORC-T001", "connect butuh path String");
            perm_check(&s, n, "database");
            declare_new(&s, s.globals, n, n->text, &T_ANY, 1, 0);
            break;
        }
        case N_APP: {
            Ty *at = infer(&s, s.globals, n->a);
            if (at->k != TY_STR && at->k != TY_ANY) serr(&s, n->a, "MORC-T001", "judul app harus String");
            break;
        }
        case N_WINDOW: ui_items(&s, s.globals, n->a, 1); break;
        case N_FUNC: case N_STRUCT: case N_ENUM: case N_TRAIT: case N_IMPL:
        case N_SECURITY: case N_ALLOW: case N_DENY:
            break;
        default: stmt(&s, s.globals, n);
        }
    }
    /* pass 2: tubuh fungsi yang belum dianalisis */
    for (size_t k = 0; k < s.nfn; k++) if (s.fns[k].state == 0) analyze_fn(&s, &s.fns[k]);

    if (dl->n > first) qsort(dl->v + first, dl->n - first, sizeof *dl->v, cmp_diag);
    arena_free(&s.ar);
    return diag_error_count(dl) - before;
}
