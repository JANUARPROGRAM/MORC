#include "morc/bytecode.h"
#include "morc/util.h"
#include <errno.h>
#include <stdlib.h>
#include <string.h>

typedef struct CVar CVar;
struct CVar {
    const char *name;
    int slot, global, type_idx, thunk;
    CVar *next;
};
typedef struct CScope CScope;
struct CScope {
    CVar *vars;
    CScope *parent;
    int global;
};
typedef struct Loop Loop;
struct Loop {
    size_t *brk, *cont;
    size_t nbrk, ncont, cbrk, ccont;
    Loop *outer;
};
typedef struct { const char *name; int idx; const Node *decl; } FnEnt;
typedef struct { int fi; const Node *expr; } Thunk;

typedef struct {
    Module *m;
    MorcArena ar;
    int fi; /* indeks Func saat ini */
    CScope *sc, *gscope;
    Loop *loop;
    int in_fn;
    size_t *gives, ngives, cgives;
    FnEnt *fns;
    size_t nfn;
    const Node **structs;
    size_t nst;
    const Node **enums;
    size_t nen;
    Thunk *thunks;
    size_t nthunks, cthunks;
} C;

#define F (&c->m->funcs[c->fi])

#define VPUSH(arr, n, cap, item)                                              \
    do {                                                                      \
        if ((n) == (cap)) {                                                   \
            (cap) = (cap) ? (cap) * 2 : 8;                                    \
            (arr) = morc_xrealloc_array((arr), (cap), sizeof *(arr));              \
        }                                                                     \
        (arr)[(n)++] = (item);                                                \
    } while (0)

/* ---------- modul ---------- */

Module *module_new(void) {
    Module *m = morc_xmalloc(sizeof *m);
    memset(m, 0, sizeof *m);
    snprintf(m->profile, sizeof m->profile, "standard");
    return m;
}

void module_free(Module *m) {
    if (!m) return;
    for (size_t i = 0; i < m->nconsts; i++) free(m->consts[i].s);
    free(m->consts);
    for (size_t i = 0; i < m->ntypes; i++) free(m->types[i]);
    free(m->types);
    for (size_t i = 0; i < m->nstructs; i++) {
        free(m->structs[i].name);
        for (int k = 0; k < m->structs[i].nfields; k++) free(m->structs[i].fnames[k]);
        free(m->structs[i].fnames);
        free(m->structs[i].ftypes);
    }
    free(m->structs);
    for (size_t i = 0; i < m->nenums; i++) {
        free(m->enums[i].name);
        for (int v = 0; v < m->enums[i].nvariants; v++) { free(m->enums[i].variants[v].name); free(m->enums[i].variants[v].ftypes); }
        free(m->enums[i].variants);
    }
    free(m->enums);
    for (size_t i = 0; i < m->nfuncs; i++) {
        Func *f = &m->funcs[i];
        free(f->name);
        free(f->code);
        for (size_t k = 0; k < f->nslot_names; k++) free(f->slot_names[k]);
        free(f->slot_names);
        free(f->ptypes);
    }
    free(m->funcs);
    for (size_t i = 0; i < m->nperms; i++) free(m->perms[i]);
    free(m->perms);
    free(m->perm_len);
    for (size_t i = 0; i < m->nglobals; i++) free(m->gnames[i]);
    free(m->gnames);
    for (size_t i = 0; i < m->nallow; i++) free(m->allow[i]);
    free(m->allow);
    for (size_t i = 0; i < m->ndeny; i++) free(m->deny[i]);
    free(m->deny);
    for (size_t i = 0; i < m->nfiles; i++) { free(m->file_names[i]); free(m->file_texts[i]); }
    free(m->file_names);
    free(m->file_texts);
    free(m->file_lens);
    free(m);
}

const char *op_name(int op) {
    static const char *N[] = {
#define X(n) #n,
        MORC_OPS(X)
#undef X
    };
    return op >= 0 && op < OP__COUNT ? N[op] : "?";
}

/* ---------- pool ---------- */

static int cstr(C *c, const char *s) {
    Module *m = c->m;
    size_t n = strlen(s);
    for (size_t i = 0; i < m->nconsts; i++)
        if (m->consts[i].kind == 2 && m->consts[i].n == n && memcmp(m->consts[i].s, s, n) == 0) return (int)i;
    Const k;
    memset(&k, 0, sizeof k);
    k.kind = 2;
    k.s = morc_xstrndup(s, n);
    k.n = n;
    VPUSH(m->consts, m->nconsts, m->ccap, k);
    return (int)m->nconsts - 1;
}

static int cint(C *c, long long v) {
    Module *m = c->m;
    for (size_t i = 0; i < m->nconsts; i++)
        if (m->consts[i].kind == 0 && m->consts[i].i == v) return (int)i;
    Const k;
    memset(&k, 0, sizeof k);
    k.i = v;
    VPUSH(m->consts, m->nconsts, m->ccap, k);
    return (int)m->nconsts - 1;
}

static int cfloat(C *c, double v) {
    Module *m = c->m;
    for (size_t i = 0; i < m->nconsts; i++)
        if (m->consts[i].kind == 1 && memcmp(&m->consts[i].f, &v, sizeof v) == 0) return (int)i;
    Const k;
    memset(&k, 0, sizeof k);
    k.kind = 1;
    k.f = v;
    VPUSH(m->consts, m->nconsts, m->ccap, k);
    return (int)m->nconsts - 1;
}

static void unparse_type(const Node *t, char *buf, size_t n) {
    char tmp[256];
    if (t->flags & F_BORROW) {
        unparse_type(t->a, tmp, sizeof tmp);
        snprintf(buf, n, "borrow %s%s", (t->flags & F_MUT) ? "mut " : "", tmp);
    } else if (!strcmp(t->text, "Tuple")) {
        size_t o = (size_t)snprintf(buf, n, "(");
        for (size_t i = 0; i < t->kids.n && o < n; i++) {
            unparse_type(t->kids.v[i], tmp, sizeof tmp);
            o += (size_t)snprintf(buf + o, n - o, "%s%s", i ? ", " : "", tmp);
        }
        if (o < n) snprintf(buf + o, n - o, ")");
    } else {
        size_t o = (size_t)snprintf(buf, n, "%s", t->text);
        if (t->kids.n && o < n) {
            o += (size_t)snprintf(buf + o, n - o, "<");
            for (size_t i = 0; i < t->kids.n && o < n; i++) {
                unparse_type(t->kids.v[i], tmp, sizeof tmp);
                o += (size_t)snprintf(buf + o, n - o, "%s%s", i ? ", " : "", tmp);
            }
            if (o < n) snprintf(buf + o, n - o, ">");
        }
    }
    if ((t->flags & F_OPTIONAL) && strlen(buf) + 1 < n) strcat(buf, "?");
}

static int ctype(C *c, const Node *t) {
    char buf[1024];
    unparse_type(t, buf, sizeof buf);
    Module *m = c->m;
    for (size_t i = 0; i < m->ntypes; i++)
        if (!strcmp(m->types[i], buf)) return (int)i;
    char *s = morc_xstrdup(buf);
    VPUSH(m->types, m->ntypes, m->tcap, s);
    return (int)m->ntypes - 1;
}

static int cperm(C *c, const int *p, int n) {
    Module *m = c->m;
    int *copy = morc_xmalloc((size_t)(n ? n : 1) * sizeof *copy);
    memcpy(copy, p, (size_t)n * sizeof *copy);
    if (m->nperms == m->pcap) {
        m->pcap = m->pcap ? m->pcap * 2 : 8;
        m->perms = morc_xrealloc_array(m->perms, m->pcap, sizeof *m->perms);
        m->perm_len = morc_xrealloc_array(m->perm_len, m->pcap, sizeof *m->perm_len);
    }
    m->perms[m->nperms] = copy;
    m->perm_len[m->nperms] = n;
    return (int)m->nperms++;
}

/* ---------- emit ---------- */

static size_t emit(C *c, int op, int a, int b, int cc, int d, const Node *at) {
    Func *f = F;
    if (f->ncode == f->cap) {
        f->cap = f->cap ? f->cap * 2 : 32;
        f->code = morc_xrealloc_array(f->code, f->cap, sizeof *f->code);
    }
    Ins *i = &f->code[f->ncode];
    i->op = op;
    i->a = a;
    i->b = b;
    i->c = cc;
    i->d = d;
    i->line = at ? at->line : 0;
    i->col = at ? at->col : 0;
    i->file = at ? at->file : 0;
    return f->ncode++;
}

static void patch(C *c, size_t at, size_t target) { F->code[at].a = (int)target; }
static size_t here(C *c) { return F->ncode; }

static int alloc_slot(C *c, const char *name) {
    Func *f = F;
    char *nm = morc_xstrdup(name);
    VPUSH(f->slot_names, f->nslot_names, f->slot_cap, nm);
    return f->nlocals++;
}

static void fail_op(C *c, const Node *at, const char *code, const char *msg) {
    emit(c, OP_FAIL, cstr(c, code), cstr(c, msg), 0, 0, at);
    emit(c, OP_NULL, 0, 0, 0, 0, at); /* menjaga keseimbangan tumpukan untuk ekspresi */
}

/* ---------- lingkup ---------- */

static CScope *push_scope(C *c, int global) {
    CScope *s = arena_alloc(&c->ar, sizeof *s);
    s->parent = c->sc;
    s->global = global;
    c->sc = s;
    return s;
}
static void pop_scope(C *c) { c->sc = c->sc->parent; }

static CVar *find_var(C *c, const char *name) {
    for (CScope *s = c->sc; s; s = s->parent)
        for (CVar *v = s->vars; v; v = v->next)
            if (!strcmp(v->name, name)) return v;
    return NULL;
}

static CVar *declare(C *c, const char *name, int type_idx) {
    CVar *v = arena_alloc(&c->ar, sizeof *v);
    v->name = arena_strdup(&c->ar, name);
    v->type_idx = type_idx;
    v->thunk = -1;
    if (c->sc->global) {
        Module *m = c->m;
        char *nm = morc_xstrdup(name);
        VPUSH(m->gnames, m->nglobals, m->gcap, nm);
        v->global = 1;
        v->slot = (int)m->nglobals - 1;
    } else {
        v->slot = alloc_slot(c, name);
    }
    v->next = c->sc->vars;
    c->sc->vars = v;
    return v;
}

static int is_place(const Node *n) { return n->kind == N_IDENT || n->kind == N_MEMBER || n->kind == N_INDEX; }

static const FnEnt *find_fn(C *c, const char *name) {
    for (size_t i = 0; i < c->nfn; i++)
        if (!strcmp(c->fns[i].name, name)) return &c->fns[i];
    return NULL;
}
static int find_struct_idx(C *c, const char *name) {
    for (size_t i = 0; i < c->nst; i++)
        if (!strcmp(c->structs[i]->text, name)) return (int)i;
    return -1;
}

static int find_enum_idx(C *c, const char *name) {
    for (size_t i = 0; i < c->nen; i++)
        if (!strcmp(c->enums[i]->text, name)) return (int)i;
    return -1;
}
static int variant_idx(C *c, int ei, const char *vname) {
    const Node *e = c->enums[ei];
    for (size_t i = 0; i < e->kids.n; i++)
        if (!strcmp(e->kids.v[i]->text, vname)) return (int)i;
    return -1;
}

static int binop_id(const char *op) {
    static const char *T[] = {"+", "-", "*", "/", "//", "%", "==", "!=", "<", "<=", ">", ">="};
    for (int i = 0; i < 12; i++) if (!strcmp(T[i], op)) return i;
    return -1;
}

static void cexpr(C *c, const Node *n);
static void cstmt(C *c, const Node *n);

static void ctake(C *c, const Node *e) {
    cexpr(c, e);
    emit(c, OP_TAKE, is_place(e), 0, 0, 0, e);
}

/* ---------- panggilan ---------- */

static int map_args(C *c, const Node *call, size_t np, const Node *const *params, int *perm) {
    if (call->kids.n != np) return 0;
    int *used = arena_alloc(&c->ar, (np + 1) * sizeof *used);
    for (size_t k = 0; k < np; k++) {
        const Node *arg = call->kids.v[k];
        int idx = (int)k;
        if (arg->text) {
            idx = -1;
            for (size_t j = 0; j < np; j++) if (!strcmp(params[j]->text, arg->text)) idx = (int)j;
            if (idx < 0) return 0;
        }
        if (used[idx]) return 0;
        used[idx] = 1;
        perm[k] = idx;
    }
    return 1;
}

static int is_identity(const int *p, int n) {
    for (int i = 0; i < n; i++) if (p[i] != i) return 0;
    return 1;
}

static void ccall(C *c, const Node *n) {
    const Node *callee = n->a;
    size_t na = n->kids.n;
    if (callee->kind == N_MEMBER && callee->a->kind == N_IDENT && !strcmp(callee->a->text, "fs") && !find_var(c, "fs")) {
        if (!strcmp(callee->text, "read") && na == 1) {
            cexpr(c, n->kids.v[0]->a);
            emit(c, OP_FSREAD, 0, 0, 0, 0, n);
        } else fail_op(c, n, "MORC-S001", "pemanggilan fs.* tidak valid");
        return;
    }
    if (callee->kind == N_MEMBER && callee->a->kind == N_IDENT && !find_var(c, callee->a->text)) {
        int ei = find_enum_idx(c, callee->a->text);
        if (ei >= 0) {
            int vi = variant_idx(c, ei, callee->text);
            if (vi < 0) { fail_op(c, n, "MORC-S001", "varian enum tidak terdefinisi"); return; }
            if ((int)na != c->m->enums[ei].variants[vi].nfields) { fail_op(c, n, "MORC-S004", "jumlah argumen varian tidak cocok"); return; }
            for (size_t k = 0; k < na; k++) ctake(c, n->kids.v[k]->a);
            emit(c, OP_ENUMNEW, ei, vi, (int)na, 0, n);
            return;
        }
    }
    if (callee->kind != N_IDENT) { fail_op(c, n, "MORC-T002", "ekspresi ini tidak dapat dipanggil"); return; }
    const char *name = callee->text;
    int *perm = arena_alloc(&c->ar, (na + 1) * sizeof *perm);
    const FnEnt *fe = find_fn(c, name);
    if (fe) {
        size_t np = fe->decl->kids.n;
        if (!map_args(c, n, np, (const Node *const *)fe->decl->kids.v, perm)) {
            fail_op(c, n, "MORC-S004", "jumlah/nama argumen tidak cocok dengan deklarasi fungsi");
            return;
        }
        for (size_t k = 0; k < na; k++) {
            const Node *param = fe->decl->kids.v[perm[k]];
            cexpr(c, n->kids.v[k]->a);
            if (!(param->a && (param->a->flags & F_BORROW))) emit(c, OP_TAKE, is_place(n->kids.v[k]->a), 0, 0, 0, n->kids.v[k]->a);
        }
        emit(c, OP_CALL, fe->idx, (int)na, is_identity(perm, (int)na) ? -1 : cperm(c, perm, (int)na), 0, n);
        return;
    }
    int si = find_struct_idx(c, name);
    if (si >= 0) {
        const Node *st = c->structs[si];
        if (!map_args(c, n, st->kids.n, (const Node *const *)st->kids.v, perm)) {
            fail_op(c, n, "MORC-S004", "jumlah/nama field tidak cocok dengan deklarasi struct");
            return;
        }
        for (size_t k = 0; k < na; k++) ctake(c, n->kids.v[k]->a);
        emit(c, OP_CONSTRUCT, si, (int)na, is_identity(perm, (int)na) ? -1 : cperm(c, perm, (int)na), 0, n);
        return;
    }
    static const char *B[] = {"len", "push", "range", "to_string", "to_float", "to_int"};
    for (int b = 0; b < 6; b++)
        if (!strcmp(name, B[b])) {
            for (size_t k = 0; k < na; k++) {
                if (b == 1 && k == 1) ctake(c, n->kids.v[k]->a);
                else cexpr(c, n->kids.v[k]->a);
            }
            emit(c, OP_CALLB, b, (int)na, 0, 0, n);
            return;
        }
    fail_op(c, callee, "MORC-S001", "fungsi tidak terdefinisi");
}

/* ---------- ekspresi ---------- */

static void cexpr(C *c, const Node *n) {
    switch (n->kind) {
    case N_INT: {
        char buf[64];
        size_t j = 0;
        for (const char *p = n->text; *p && j < sizeof buf - 1; p++) if (*p != '_') buf[j++] = *p;
        buf[j] = '\0';
        errno = 0;
        char *end;
        long long v = (buf[0] == '0' && (buf[1] == 'x' || buf[1] == 'X')) ? strtoll(buf + 2, &end, 16) : strtoll(buf, &end, 10);
        if (errno == ERANGE) { fail_op(c, n, "MORC-R004", "literal bilangan bulat di luar rentang Int 64-bit"); return; }
        emit(c, OP_CONST, cint(c, v), 0, 0, 0, n);
        return;
    }
    case N_FLOAT: {
        char buf[64];
        size_t j = 0;
        for (const char *p = n->text; *p && j < sizeof buf - 1; p++) if (*p != '_') buf[j++] = *p;
        buf[j] = '\0';
        emit(c, OP_CONST, cfloat(c, strtod(buf, NULL)), 0, 0, 0, n);
        return;
    }
    case N_BOOL: emit(c, n->text[0] == 't' ? OP_TRUE : OP_FALSE, 0, 0, 0, 0, n); return;
    case N_NULLLIT: emit(c, OP_NULL, 0, 0, 0, 0, n); return;
    case N_STR:
        if (n->kids.n == 0) { emit(c, OP_CONST, cstr(c, n->text), 0, 0, 0, n); return; }
        for (size_t k = 0; k < n->kids.n; k++) {
            const Node *p = n->kids.v[k];
            if (p->kind == N_STRLIT) emit(c, OP_CONST, cstr(c, p->text), 0, 0, 0, p);
            else cexpr(c, p->a);
        }
        emit(c, OP_CONCAT, (int)n->kids.n, 0, 0, 0, n);
        return;
    case N_IDENT: {
        CVar *v = find_var(c, n->text);
        if (!v) { fail_op(c, n, "MORC-S001", "nama tidak terdefinisi"); return; }
        if (v->thunk >= 0) emit(c, OP_CALL, v->thunk, 0, -1, 0, n);
        else emit(c, OP_LOAD, v->slot, v->global, 0, 0, n);
        return;
    }
    case N_BINARY: {
        const char *op = n->text;
        if (!strcmp(op, "and") || !strcmp(op, "or")) {
            cexpr(c, n->a);
            emit(c, OP_CHKBOOL, 0, 0, 0, 0, n->a);
            size_t j = emit(c, op[0] == 'a' ? OP_JF_KEEP : OP_JT_KEEP, 0, 0, 0, 0, n);
            cexpr(c, n->b);
            emit(c, OP_CHKBOOL, 0, 0, 0, 0, n->b);
            patch(c, j, here(c));
            return;
        }
        if (!strcmp(op, "??")) {
            cexpr(c, n->a);
            size_t j = emit(c, OP_JNN, 0, 0, 0, 0, n);
            cexpr(c, n->b);
            patch(c, j, here(c));
            return;
        }
        cexpr(c, n->a);
        cexpr(c, n->b);
        emit(c, OP_BIN, binop_id(op), 0, 0, 0, n);
        return;
    }
    case N_UNARY:
        cexpr(c, n->a);
        emit(c, n->text[0] == 'n' ? OP_NOT : OP_NEG, 0, 0, 0, 0, n);
        return;
    case N_MOVE: {
        CVar *v = n->a->kind == N_IDENT ? find_var(c, n->a->text) : NULL;
        if (!v || v->thunk >= 0) { fail_op(c, n, "MORC-T001", "'move' hanya berlaku untuk variabel"); return; }
        emit(c, OP_MOVE, v->slot, v->global, 0, 0, n->a);
        return;
    }
    case N_BORROW: cexpr(c, n->a); return;
    case N_CALL: ccall(c, n); return;
    case N_MEMBER:
        if (n->a->kind == N_IDENT && !find_var(c, n->a->text)) {
            int ei = find_enum_idx(c, n->a->text);
            if (ei >= 0) {
                int vi = variant_idx(c, ei, n->text);
                if (vi < 0 || c->m->enums[ei].variants[vi].nfields != 0) { fail_op(c, n, "MORC-S001", "varian enum tidak terdefinisi atau butuh argumen"); return; }
                emit(c, OP_ENUMNEW, ei, vi, 0, 0, n);
                return;
            }
        }
        cexpr(c, n->a);
        emit(c, OP_MEMBER, cstr(c, n->text), 0, 0, 0, n);
        return;
    case N_INDEX:
        cexpr(c, n->a);
        cexpr(c, n->b);
        emit(c, OP_INDEX, 0, n->b->line, n->b->col, 0, n);
        return;
    case N_TUPLE: case N_ARRAY:
        for (size_t k = 0; k < n->kids.n; k++) ctake(c, n->kids.v[k]);
        emit(c, n->kind == N_TUPLE ? OP_TUPLE : OP_ARRAY, (int)n->kids.n, 0, 0, 0, n);
        return;
    case N_RECORD:
        for (size_t k = 0; k < n->kids.n; k++) {
            emit(c, OP_CONST, cstr(c, n->kids.v[k]->text), 0, 0, 0, n->kids.v[k]);
            ctake(c, n->kids.v[k]->a);
        }
        emit(c, OP_RECORD, (int)n->kids.n, 0, 0, 0, n);
        return;
    case N_MAP:
        for (size_t k = 0; k < n->kids.n; k++) {
            cexpr(c, n->kids.v[k]->a);
            ctake(c, n->kids.v[k]->b);
        }
        emit(c, OP_MAP, (int)n->kids.n, 0, 0, 0, n);
        return;
    case N_EMPTYBRACE: emit(c, OP_MAP, 0, 0, 0, 0, n); return;
    case N_SQL: {
        CVar *v = find_var(c, n->text);
        if (!v || v->thunk >= 0) { fail_op(c, n, "MORC-S001", "database tidak terdefinisi"); return; }
        emit(c, OP_LOAD, v->slot, v->global, 0, 0, n);
        for (size_t k = 0; k < n->kids.n; k++) {
            emit(c, OP_CONST, cstr(c, n->kids.v[k]->text2), 0, 0, 0, n->kids.v[k]);
            cexpr(c, n->kids.v[k]);
        }
        emit(c, OP_SQL, cstr(c, n->text2), (int)n->kids.n, 0, 0, n);
        return;
    }
    default: fail_op(c, n, "MORC-R005", "ekspresi ini belum diimplementasikan"); return;
    }
}

/* ---------- pernyataan ---------- */

static void cblock(C *c, const Node *b) {
    push_scope(c, 0);
    for (size_t k = 0; k < b->kids.n; k++) cstmt(c, b->kids.v[k]);
    pop_scope(c);
}

static Loop *loop_push(C *c, Loop *l) {
    memset(l, 0, sizeof *l);
    l->outer = c->loop;
    c->loop = l;
    return l;
}
static void loop_pop(C *c, Loop *l, size_t cont_target, size_t brk_target) {
    for (size_t i = 0; i < l->ncont; i++) patch(c, l->cont[i], cont_target);
    for (size_t i = 0; i < l->nbrk; i++) patch(c, l->brk[i], brk_target);
    free(l->brk);
    free(l->cont);
    c->loop = l->outer;
}

static void cassign(C *c, const Node *n) {
    const Node *t = n->a;
    if (t->kind == N_IDENT) {
        int tidx = n->b ? ctype(c, n->b) : -1;
        if (!n->c) { /* x: Int */
            CVar *v = declare(c, t->text, tidx);
            emit(c, OP_DECLU, v->slot, v->global, tidx, 0, t);
            return;
        }
        CVar *var = find_var(c, t->text);
        ctake(c, n->c);
        if (var && !n->b && !(n->flags & F_CONST) && var->thunk < 0) {
            emit(c, OP_STORE, var->slot, var->global, var->type_idx, 0, t);
            return;
        }
        CVar *nvv = declare(c, t->text, tidx);
        emit(c, OP_DECL, nvv->slot, nvv->global, tidx, n->b && (n->b->flags & F_OPTIONAL), n->c);
        return;
    }
    ctake(c, n->c);
    cexpr(c, t->a);
    if (t->kind == N_MEMBER) {
        emit(c, OP_SETMEMBER, cstr(c, t->text), 0, 0, 0, t);
    } else {
        cexpr(c, t->b);
        emit(c, OP_SETINDEX, 0, t->b->line, t->b->col, 0, t);
    }
}

/* Menguji nilai di slot `slot` terhadap pola; lompatan gagal dikumpulkan di `fails`. Mengikat variabel pada lingkup saat ini. */
static void cpat(C *c, const Node *pat, int slot, size_t **fails, size_t *nf, size_t *cf) {
    if (pat->kind != N_PATTERN) {
        emit(c, OP_LOAD, slot, 0, 0, 0, pat);
        cexpr(c, pat);
        emit(c, OP_EQRAW, 0, 0, 0, 0, pat);
        VPUSH(*fails, *nf, *cf, emit(c, OP_JF, 0, 3, 0, 0, pat));
        return;
    }
    const char *dot = strrchr(pat->text, '.');
    if (!dot) {
        if (strcmp(pat->text, "_")) {
            CVar *v = declare(c, pat->text, -1);
            emit(c, OP_LOAD, slot, 0, 0, 0, pat);
            emit(c, OP_BIND, v->slot, 0, 0, 0, pat);
        }
        return;
    }
    char ename[256];
    size_t el = (size_t)(dot - pat->text);
    if (el >= sizeof ename) el = sizeof ename - 1;
    memcpy(ename, pat->text, el);
    ename[el] = '\0';
    int ei = find_enum_idx(c, ename);
    int vi = ei >= 0 ? variant_idx(c, ei, dot + 1) : -1;
    if (vi < 0 || (size_t)c->m->enums[ei].variants[vi].nfields != pat->kids.n) {
        fail_op(c, pat, "MORC-S001", "pola varian tidak valid");
        emit(c, OP_POP, 0, 0, 0, 0, pat);
        return;
    }
    emit(c, OP_LOAD, slot, 0, 0, 0, pat);
    emit(c, OP_ISVARIANT, ei, vi, 0, 0, pat);
    VPUSH(*fails, *nf, *cf, emit(c, OP_JF, 0, 3, 0, 0, pat));
    for (size_t k = 0; k < pat->kids.n; k++) {
        const Node *sp = pat->kids.v[k];
        if (sp->kind == N_PATTERN && !strcmp(sp->text, "_")) continue;
        int t = alloc_slot(c, "$p");
        emit(c, OP_LOAD, slot, 0, 0, 0, sp);
        emit(c, OP_PAYLOAD, (int)k, 0, 0, 0, sp);
        emit(c, OP_BIND, t, 0, 0, 0, sp);
        cpat(c, sp, t, fails, nf, cf);
    }
}

static void cstmt(C *c, const Node *n) {
    switch (n->kind) {
    case N_SHOW: cexpr(c, n->a); emit(c, OP_SHOW, 0, 0, 0, 0, n); return;
    case N_ASSIGN: cassign(c, n); return;
    case N_EXPRSTMT: cexpr(c, n->a); emit(c, OP_POP, 0, 0, 0, 0, n); return;
    case N_GIVE:
        if (!c->in_fn) { fail_op(c, n, "MORC-S003", "'give' di luar fungsi"); emit(c, OP_POP, 0, 0, 0, 0, n); return; }
        if (n->a) ctake(c, n->a);
        else emit(c, OP_NULL, 0, 0, 0, 0, n);
        VPUSH(c->gives, c->ngives, c->cgives, emit(c, OP_JMP, 0, 0, 0, 0, n));
        return;
    case N_REQUIRE:
        cexpr(c, n->a);
        emit(c, OP_CONTRACT, 0, 0, 0, 0, n);
        return;
    case N_ENSURE: return; /* di epilog fungsi */
    case N_STOP: case N_SKIP: {
        if (!c->loop) { fail_op(c, n, "MORC-S006", "stop/skip di luar loop"); emit(c, OP_POP, 0, 0, 0, 0, n); return; }
        size_t j = emit(c, OP_JMP, 0, 0, 0, 0, n);
        if (n->kind == N_STOP) VPUSH(c->loop->brk, c->loop->nbrk, c->loop->cbrk, j);
        else VPUSH(c->loop->cont, c->loop->ncont, c->loop->ccont, j);
        return;
    }
    case N_IF: {
        cexpr(c, n->a);
        size_t jf = emit(c, OP_JF, 0, 3, 0, 0, n->a);
        cblock(c, n->b);
        if (n->c) {
            size_t je = emit(c, OP_JMP, 0, 0, 0, 0, n);
            patch(c, jf, here(c));
            if (n->c->kind == N_IF) cstmt(c, n->c);
            else cblock(c, n->c);
            patch(c, je, here(c));
        } else patch(c, jf, here(c));
        return;
    }
    case N_REPEAT: {
        cexpr(c, n->a);
        int h = alloc_slot(c, "$repeat");
        alloc_slot(c, "$count");
        emit(c, OP_REPEAT_INIT, h, 0, 0, 0, n->a);
        size_t head = here(c);
        size_t jn = emit(c, OP_REPEAT_NEXT, h, 0, 0, 0, n);
        Loop l;
        loop_push(c, &l);
        cblock(c, n->b);
        emit(c, OP_JMP, (int)head, 0, 0, 0, n);
        F->code[jn].b = (int)here(c);
        loop_pop(c, &l, head, here(c));
        return;
    }
    case N_WHILE: {
        size_t head = here(c);
        cexpr(c, n->a);
        size_t jf = emit(c, OP_JF, 0, 4, 0, 0, n->a);
        Loop l;
        loop_push(c, &l);
        cblock(c, n->b);
        emit(c, OP_JMP, (int)head, 0, 0, 0, n);
        patch(c, jf, here(c));
        loop_pop(c, &l, head, here(c));
        return;
    }
    case N_FOR: {
        cexpr(c, n->a);
        int h = alloc_slot(c, "$seq");
        alloc_slot(c, "$idx");
        alloc_slot(c, "$total");
        emit(c, OP_FOR_INIT, h, 0, 0, 0, n->a);
        push_scope(c, 0);
        CVar *v = declare(c, n->text, -1);
        size_t head = here(c);
        size_t jn = emit(c, OP_FOR_NEXT, h, 0, v->slot, is_place(n->a), n);
        Loop l;
        loop_push(c, &l);
        cblock(c, n->b);
        emit(c, OP_JMP, (int)head, 0, 0, 0, n);
        F->code[jn].b = (int)here(c);
        loop_pop(c, &l, head, here(c));
        pop_scope(c);
        return;
    }
    case N_MATCH: {
        cexpr(c, n->a);
        int sub = alloc_slot(c, "$match");
        emit(c, OP_BIND, sub, 0, 0, 0, n);
        size_t *ends = NULL, nends = 0, cends = 0;
        for (size_t k = 0; k < n->kids.n; k++) {
            const Node *arm = n->kids.v[k], *pat = arm->a;
            size_t *fails = NULL, nf = 0, cf = 0;
            push_scope(c, 0);
            cpat(c, pat, sub, &fails, &nf, &cf);
            cblock(c, arm->b);
            pop_scope(c);
            VPUSH(ends, nends, cends, emit(c, OP_JMP, 0, 0, 0, 0, n));
            for (size_t j = 0; j < nf; j++) patch(c, fails[j], here(c));
            free(fails);
        }
        for (size_t i = 0; i < nends; i++) patch(c, ends[i], here(c));
        free(ends);
        return;
    }
    case N_UNSAFE: cblock(c, n->b); return;
    case N_TRANSACTION: {
        CVar *v = find_var(c, n->text);
        if (!v || v->thunk >= 0) { fail_op(c, n, "MORC-S001", "database tidak terdefinisi"); emit(c, OP_POP, 0, 0, 0, 0, n); return; }
        emit(c, OP_LOAD, v->slot, v->global, 0, 0, n);
        emit(c, OP_DBTX, 0, 0, 0, 0, n);
        cblock(c, n->b);
        emit(c, OP_LOAD, v->slot, v->global, 0, 0, n);
        emit(c, OP_DBTX, 1, 0, 0, 0, n);
        return;
    }
    case N_STRUCT: case N_FUNC: return;
    default: fail_op(c, n, "MORC-R005", "pernyataan ini belum diimplementasikan pada runtime ini"); emit(c, OP_POP, 0, 0, 0, 0, n); return;
    }
}

/* ---------- fungsi ---------- */

static int new_func(C *c, const char *name, int nparams, const Node *at) {
    Module *m = c->m;
    Func f;
    memset(&f, 0, sizeof f);
    f.name = morc_xstrdup(name);
    f.nparams = nparams;
    f.rettype = -1;
    f.line = at ? at->line : 0;
    f.col = at ? at->col : 0;
    f.ptypes = morc_xmalloc((size_t)(nparams ? nparams : 1) * sizeof *f.ptypes);
    for (int i = 0; i < nparams; i++) f.ptypes[i] = -1;
    VPUSH(m->funcs, m->nfuncs, m->fcap, f);
    return (int)m->nfuncs - 1;
}

static void compile_function(C *c, const FnEnt *fe) {
    const Node *fn = fe->decl;
    c->fi = fe->idx;
    c->in_fn = 1;
    c->loop = NULL;
    c->ngives = 0;
    c->sc = c->gscope;
    push_scope(c, 0);
    for (size_t k = 0; k < fn->kids.n; k++) {
        const Node *p = fn->kids.v[k];
        F->ptypes[k] = p->a ? ctype(c, p->a) : -1;
        CVar *v = declare(c, p->text, F->ptypes[k]);
        (void)v;
    }
    F->rettype = fn->a ? ctype(c, fn->a) : -1;
    cblock(c, fn->b);
    emit(c, OP_NULL, 0, 0, 0, 0, fn);
    for (size_t i = 0; i < c->ngives; i++) patch(c, c->gives[i], here(c));
    if (F->rettype >= 0) emit(c, OP_CHKRET, 0, 0, F->rettype, 0, fn);
    int rs = alloc_slot(c, "result");
    emit(c, OP_BIND, rs, 0, 0, 0, fn);
    push_scope(c, 0);
    CVar *rv = arena_alloc(&c->ar, sizeof *rv);
    rv->name = "result";
    rv->slot = rs;
    rv->type_idx = -1;
    rv->thunk = -1;
    rv->next = c->sc->vars;
    c->sc->vars = rv;
    for (size_t k = 0; k < fn->b->kids.n; k++) {
        const Node *st = fn->b->kids.v[k];
        if (st->kind != N_ENSURE) continue;
        cexpr(c, st->a);
        emit(c, OP_CONTRACT, 1, cstr(c, fn->text), 0, 0, st);
    }
    pop_scope(c);
    emit(c, OP_LOAD, rs, 0, 0, 0, fn);
    emit(c, OP_RET, 0, 0, 0, 0, fn);
    pop_scope(c);
    c->in_fn = 0;
}

Module *compile_program(const Node *prog, const MorcDiagList *files) {
    C c;
    memset(&c, 0, sizeof c);
    c.m = module_new();
    c.m->nfiles = files->nfiles;
    c.m->file_names = morc_xmalloc((files->nfiles + 1) * sizeof *c.m->file_names);
    c.m->file_texts = morc_xmalloc((files->nfiles + 1) * sizeof *c.m->file_texts);
    c.m->file_lens = morc_xmalloc((files->nfiles + 1) * sizeof *c.m->file_lens);
    for (size_t i = 0; i < files->nfiles; i++) {
        c.m->file_names[i] = morc_xstrdup(files->files[i].name);
        c.m->file_texts[i] = morc_xstrndup(files->files[i].src ? files->files[i].src : "", files->files[i].src ? files->files[i].len : 0);
        c.m->file_lens[i] = files->files[i].src ? files->files[i].len : 0;
    }
    new_func(&c, "<main>", 0, prog);

    /* struct dan fungsi (hoisting) */
    size_t cap_s = 0;
    for (size_t k = 0; k < prog->kids.n; k++) {
        const Node *n = prog->kids.v[k];
        if (n->kind != N_STRUCT) continue;
        VPUSH(c.structs, c.nst, cap_s, n);
        StructDecl sd;
        memset(&sd, 0, sizeof sd);
        sd.name = morc_xstrdup(n->text);
        sd.owned = (n->flags & F_OWNED) != 0;
        sd.nfields = (int)n->kids.n;
        sd.fnames = morc_xmalloc((n->kids.n + 1) * sizeof *sd.fnames);
        sd.ftypes = morc_xmalloc((n->kids.n + 1) * sizeof *sd.ftypes);
        for (size_t i = 0; i < n->kids.n; i++) {
            sd.fnames[i] = morc_xstrdup(n->kids.v[i]->text);
            sd.ftypes[i] = ctype(&c, n->kids.v[i]->a);
        }
        VPUSH(c.m->structs, c.m->nstructs, c.m->scap, sd);
    }
    size_t cap_e = 0;
    for (size_t k = 0; k < prog->kids.n; k++) {
        const Node *n = prog->kids.v[k];
        if (n->kind != N_ENUM) continue;
        VPUSH(c.enums, c.nen, cap_e, n);
        EnumDecl ed;
        memset(&ed, 0, sizeof ed);
        ed.name = morc_xstrdup(n->text);
        ed.nvariants = (int)n->kids.n;
        ed.variants = morc_xmalloc((n->kids.n + 1) * sizeof *ed.variants);
        for (size_t v = 0; v < n->kids.n; v++) {
            const Node *vn = n->kids.v[v];
            VariantDecl *vd = &ed.variants[v];
            vd->name = morc_xstrdup(vn->text);
            vd->nfields = (int)vn->kids.n;
            vd->ftypes = morc_xmalloc((vn->kids.n + 1) * sizeof *vd->ftypes);
            for (size_t f = 0; f < vn->kids.n; f++) vd->ftypes[f] = ctype(&c, vn->kids.v[f]);
        }
        VPUSH(c.m->enums, c.m->nenums, c.m->ecap, ed);
    }
    size_t cap_f = 0;
    for (size_t k = 0; k < prog->kids.n; k++) {
        const Node *n = prog->kids.v[k];
        if (n->kind != N_FUNC) continue;
        FnEnt fe;
        fe.name = n->text;
        fe.decl = n;
        fe.idx = new_func(&c, n->text, (int)n->kids.n, n);
        VPUSH(c.fns, c.nfn, cap_f, fe);
    }

    /* direktif keamanan */
    for (size_t k = 0; k < prog->kids.n; k++) {
        const Node *n = prog->kids.v[k];
        if (n->kind == N_SECURITY) snprintf(c.m->profile, sizeof c.m->profile, "%s", n->text);
        else if (n->kind == N_ALLOW) { char *s = morc_xstrdup(n->text); VPUSH(c.m->allow, c.m->nallow, c.m->aacap, s); }
        else if (n->kind == N_DENY) { char *s = morc_xstrdup(n->text); VPUSH(c.m->deny, c.m->ndeny, c.m->dcap, s); }
    }

    /* main */
    c.fi = 0;
    c.sc = NULL;
    c.gscope = push_scope(&c, 1);
    for (size_t k = 0; k < prog->kids.n; k++) {
        const Node *n = prog->kids.v[k];
        switch (n->kind) {
        case N_STATE: {
            int tidx = n->b ? ctype(&c, n->b) : -1;
            ctake(&c, n->a);
            CVar *v = declare(&c, n->text, tidx);
            emit(&c, OP_DECL, v->slot, v->global, tidx, n->b && (n->b->flags & F_OPTIONAL), n);
            break;
        }
        case N_COMPUTED: {
            int fi = new_func(&c, n->text, 0, n);
            Thunk t = {fi, n->a};
            VPUSH(c.thunks, c.nthunks, c.cthunks, t);
            CVar *v = declare(&c, n->text, -1);
            v->thunk = fi;
            break;
        }
        case N_FUNC: case N_STRUCT: case N_SECURITY: case N_ALLOW: case N_DENY: break;
        case N_ENUM: break;
        case N_TRAIT: case N_IMPL:
            fail_op(&c, n, "MORC-R005", "deklarasi trait/impl belum diimplementasikan pada runtime ini");
            emit(&c, OP_POP, 0, 0, 0, 0, n);
            break;
        case N_DATABASE: {
            cexpr(&c, n->a);
            emit(&c, OP_DBOPEN, 0, 0, 0, 0, n);
            CVar *v = declare(&c, n->text, -1);
            emit(&c, OP_DECL, v->slot, v->global, -1, 0, n);
            break;
        }
        case N_APP: case N_WINDOW:
            fail_op(&c, n, "MORC-R005", n->kind == N_APP ? "fitur 'app' belum diimplementasikan pada runtime ini (UI: M8)"
                                                         : "fitur 'window' belum diimplementasikan pada runtime ini (UI: M8)");
            emit(&c, OP_POP, 0, 0, 0, 0, n);
            break;
        default: cstmt(&c, n);
        }
    }
    emit(&c, OP_HALT, 0, 0, 0, 0, NULL);

    for (size_t i = 0; i < c.nfn; i++) compile_function(&c, &c.fns[i]);
    for (size_t i = 0; i < c.nthunks; i++) {
        c.fi = c.thunks[i].fi;
        c.in_fn = 0;
        c.loop = NULL;
        c.sc = c.gscope;
        push_scope(&c, 0);
        cexpr(&c, c.thunks[i].expr);
        emit(&c, OP_RET, 0, 0, 0, 0, c.thunks[i].expr);
        pop_scope(&c);
    }
    free(c.fns);
    free(c.enums);
    free(c.structs);
    free(c.thunks);
    free(c.gives);
    arena_free(&c.ar);
    return c.m;
}
