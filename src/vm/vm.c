#include "morc/bytecode.h"
#include "morc/parser.h"
#include "morc/rt.h"
#include "morc/util.h"
#include <limits.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#define MAX_DEPTH 1000
#define STACK_MAX ((size_t)1 << 20)
#define MAX_ARGS 64
#define FL_OPT 1
#define FL_MOVED 2

typedef struct { const Func *f; const Ins *ret; size_t base; } Frame;

static Val UNSET_VAL = {.t = V_UNSET};

static const char *BINOPS[] = {"+", "-", "*", "/", "//", "%", "==", "!=", "<", "<=", ">", ">="};
static const char *BUILTINS[] = {"len", "push", "range", "to_string", "to_float", "to_int"};
static const char *CHK_WHAT[] = {"operand logika", "prasyarat", "pascasyarat", "kondisi 'if'", "kondisi 'while'"};

int vm_run(const Module *m, MorcDiagList *dl, FILE *out) { return vm_run_ex(m, dl, out, NULL); }

static void trace_val(FILE *tr, const Val *v) {
    SB sb = {0};
    fmt_val(v, &sb, 1);
    if (sb.n > 60) { sb.p[57] = '\0'; fprintf(tr, "%s...", sb.p); }
    else fputs(sb.p ? sb.p : "", tr);
    free(sb.p);
}

static int vm_exec(const Module *m, MorcDiagList *dl, FILE *out, FILE *trace_file, unsigned long long max_steps);

int vm_run_ex(const Module *m, MorcDiagList *dl, FILE *out, const VmOptions *opt) {
    return vm_exec(m, dl, out, opt ? opt->trace : NULL, opt ? opt->max_steps : 0);
}

static int vm_exec(const Module *m, MorcDiagList *dl, FILE *out, FILE *trace_file, unsigned long long max_steps) {
    FILE *volatile tr = trace_file;
    volatile unsigned long long steps = 0;
    volatile size_t tseq = 0;
    MorcArena ar = {0};
    I it;
    memset(&it, 0, sizeof it);
    it.ar = &ar;
    it.dl = dl;
    it.out = out;
    snprintf(it.profile, sizeof it.profile, "%s", m->profile);

    for (size_t i = 0; i < m->nallow + m->ndeny; i++) {
        int is_allow = i < m->nallow;
        Node *nd = arena_alloc(&ar, sizeof *nd);
        nd->kind = is_allow ? N_ALLOW : N_DENY;
        nd->text = arena_strdup(&ar, is_allow ? m->allow[i] : m->deny[i - m->nallow]);
        nodevec_push(&ar, is_allow ? &it.allow : &it.deny, nd);
    }

    int rc = 0;
    Node **types = arena_alloc(&ar, (m->ntypes + 1) * sizeof *types);
    for (size_t i = 0; i < m->ntypes; i++) {
        MorcDiagList tmp;
        diag_init(&tmp, "", NULL, 0);
        types[i] = parse_type_text(m->types[i], &tmp, &ar);
        diag_free(&tmp);
        if (!types[i]) {
            fprintf(stderr, "morc: modul bytecode rusak (tipe tidak valid: %s)\n", m->types[i]);
            arena_free(&ar);
            return 2;
        }
    }
    Node **snodes = arena_alloc(&ar, (m->nstructs + 1) * sizeof *snodes);
    for (size_t i = 0; i < m->nstructs; i++) {
        const StructDecl *sd = &m->structs[i];
        Node *st = arena_alloc(&ar, sizeof *st);
        st->kind = N_STRUCT;
        st->text = arena_strdup(&ar, sd->name);
        if (sd->owned) st->flags |= F_OWNED;
        for (int k = 0; k < sd->nfields; k++) {
            Node *f = arena_alloc(&ar, sizeof *f);
            f->kind = N_FIELD;
            f->text = arena_strdup(&ar, sd->fnames[k]);
            if (sd->ftypes[k] < 0 || (size_t)sd->ftypes[k] >= m->ntypes) { arena_free(&ar); return 2; }
            f->a = types[sd->ftypes[k]];
            nodevec_push(&ar, &st->kids, f);
        }
        snodes[i] = st;
        nodevec_push(&ar, &it.structs, st);
    }
    Node **enodes = arena_alloc(&ar, (m->nenums + 1) * sizeof *enodes);
    for (size_t i = 0; i < m->nenums; i++) {
        const EnumDecl *e = &m->enums[i];
        Node *ed = arena_alloc(&ar, sizeof *ed);
        ed->kind = N_ENUM;
        ed->text = arena_strdup(&ar, e->name);
        for (int vv = 0; vv < e->nvariants; vv++) {
            Node *vn = arena_alloc(&ar, sizeof *vn);
            vn->kind = N_VARIANT;
            vn->text = arena_strdup(&ar, e->variants[vv].name);
            for (int k = 0; k < e->variants[vv].nfields; k++) {
                int ti = e->variants[vv].ftypes[k];
                if (ti < 0 || (size_t)ti >= m->ntypes) { arena_free(&ar); return 2; }
                nodevec_push(&ar, &vn->kids, types[ti]);
            }
            nodevec_push(&ar, &ed->kids, vn);
        }
        enodes[i] = ed;
        nodevec_push(&ar, &it.enums, ed);
    }
    Val **cv = arena_alloc(&ar, (m->nconsts + 1) * sizeof *cv);
    for (size_t i = 0; i < m->nconsts; i++) {
        const Const *k = &m->consts[i];
        cv[i] = k->kind == 0 ? mk_int(&it, k->i) : k->kind == 1 ? mk_float(&it, k->f) : mk_str(&it, k->s, k->n);
    }

    Val **stk = morc_xmalloc(STACK_MAX * sizeof *stk);
    unsigned char *fl = calloc(STACK_MAX, 1);
    Val **G = morc_xmalloc((m->nglobals + 1) * sizeof *G);
    unsigned char *gfl = calloc(m->nglobals + 1, 1);
    Frame *fr = morc_xmalloc((MAX_DEPTH + 4) * sizeof *fr);
    for (size_t i = 0; i < m->nglobals; i++) G[i] = &UNSET_VAL;
    if (!fl || !gfl) { fputs("morc: kehabisan memori\n", stderr); exit(2); }

    Node loc, ploc, iloc;
    memset(&loc, 0, sizeof loc);
    loc.kind = N_CALL;
    ploc = loc;
    ploc.kind = N_IDENT;
    iloc = loc;
    size_t sp = 0, nfr = 0, base = 0;
    const Ins *ip = NULL;

    if (setjmp(it.jb)) {
        rc = 1;
        goto done;
    }
    if (tr) fprintf(tr, "[%04zu]  program.start  profil=%s\n", ++tseq, m->profile);

    const Func *main_f = &m->funcs[0];
    for (int i = 0; i < main_f->nlocals; i++) stk[i] = &UNSET_VAL;
    sp = (size_t)main_f->nlocals;
    fr[0].f = main_f;
    fr[0].ret = NULL;
    fr[0].base = 0;
    nfr = 1;
    ip = main_f->code;

#define PUSH(v)                                                                   \
    do {                                                                          \
        if (sp >= STACK_MAX) rt_fail(&it, &loc, "MORC-R003", "tumpukan VM habis"); \
        stk[sp++] = (v);                                                          \
    } while (0)
#define POP() (stk[--sp])
#define TRACE_HEAD() fprintf(tr, "[%04zu] %4d:%-3d  ", ++tseq, in->line, in->col)
#define SLOT(isg, s) ((isg) ? &G[(s)] : &stk[base + (size_t)(s)])
#define FLAG(isg, s) ((isg) ? &gfl[(s)] : &fl[base + (size_t)(s)])
#define SLOTNAME(isg, s) ((isg) ? m->gnames[(s)] : ((size_t)(s) < fr[nfr - 1].f->nslot_names ? fr[nfr - 1].f->slot_names[(s)] : "?"))

    for (;;) {
        const Ins *in = ip++;
        if (max_steps && ++steps > max_steps) {
            loc.line = in->line; loc.col = in->col; loc.file = in->file;
            rt_fail(&it, &loc, "MORC-R003", "batas langkah eksekusi (%llu instruksi) terlampaui (--max-steps)", max_steps);
        }
        loc.line = ploc.line = in->line;
        loc.col = ploc.col = in->col;
        loc.file = ploc.file = iloc.file = in->file;
        switch (in->op) {
        case OP_NOP: break;
        case OP_CONST: PUSH(cv[in->a]); break;
        case OP_NULL: PUSH(mk_null(&it)); break;
        case OP_TRUE: PUSH(mk_bool(&it, 1)); break;
        case OP_FALSE: PUSH(mk_bool(&it, 0)); break;
        case OP_POP: sp--; break;
        case OP_LOAD: case OP_MOVE: {
            Val **sl = SLOT(in->b, in->a);
            unsigned char *f_ = FLAG(in->b, in->a);
            if (*f_ & FL_MOVED)
                rt_fail(&it, &loc, "MORC-M001", "'%s' sudah dipindahkan dengan 'move' dan tidak boleh dipakai lagi", SLOTNAME(in->b, in->a));
            if (*sl == &UNSET_VAL)
                rt_fail(&it, &loc, "MORC-S005", "variabel '%s' dipakai sebelum diberi nilai", SLOTNAME(in->b, in->a));
            if (in->op == OP_MOVE) *f_ |= FL_MOVED;
            PUSH(*sl);
            break;
        }
        case OP_DECL: {
            Val *v = POP();
            if (in->c >= 0) check_declared(&it, &loc, types[in->c], &v);
            *SLOT(in->b, in->a) = v;
            *FLAG(in->b, in->a) = (v->t == V_NULL || in->d) ? FL_OPT : 0;
            if (tr && SLOTNAME(in->b, in->a)[0] != '$') {
                TRACE_HEAD();
                fprintf(tr, "var.assign    %s = ", SLOTNAME(in->b, in->a));
                trace_val(tr, v);
                fputc('\n', tr);
            }
            break;
        }
        case OP_DECLU:
            *SLOT(in->b, in->a) = &UNSET_VAL;
            *FLAG(in->b, in->a) = 0;
            break;
        case OP_STORE: {
            Val *v = POP();
            Val **sl = SLOT(in->b, in->a);
            unsigned char *f_ = FLAG(in->b, in->a);
            if (in->c >= 0) {
                check_declared(&it, &loc, types[in->c], &v);
            } else if ((*sl)->t != V_UNSET) {
                VT old = (*sl)->t, nw = v->t;
                if (nw == V_NULL) {
                    if (!(*f_ & FL_OPT) && old != V_NULL)
                        rt_fail(&it, &loc, "MORC-T003", "null hanya sah untuk tipe Option; '%s' bertipe %s", SLOTNAME(in->b, in->a), tname(*sl));
                } else if (old != V_NULL && old != nw) {
                    if (old == V_FLOAT && nw == V_INT) v = mk_float(&it, (double)v->i);
                    else
                        rt_fail(&it, &loc, "MORC-T001", "tipe '%s' tidak boleh berubah (dari %s ke %s)", SLOTNAME(in->b, in->a), tname(*sl), tname(v));
                }
            }
            if (v->t == V_NULL) *f_ |= FL_OPT;
            *f_ &= (unsigned char)~FL_MOVED;
            *sl = v;
            if (tr && SLOTNAME(in->b, in->a)[0] != '$') {
                TRACE_HEAD();
                fprintf(tr, "var.assign    %s = ", SLOTNAME(in->b, in->a));
                trace_val(tr, v);
                fputc('\n', tr);
            }
            break;
        }
        case OP_BIN: {
            Val *r = stk[--sp], *l = stk[--sp], *res = NULL;
            if (l->t == V_INT && r->t == V_INT) {
                long long x = l->i, y = r->i, z;
                switch (in->a) {
                case 0: if (!__builtin_add_overflow(x, y, &z)) res = mk_int(&it, z); break;
                case 1: if (!__builtin_sub_overflow(x, y, &z)) res = mk_int(&it, z); break;
                case 2: if (!__builtin_mul_overflow(x, y, &z)) res = mk_int(&it, z); break;
                case 6: res = mk_bool(&it, x == y); break;
                case 7: res = mk_bool(&it, x != y); break;
                case 8: res = mk_bool(&it, x < y); break;
                case 9: res = mk_bool(&it, x <= y); break;
                case 10: res = mk_bool(&it, x > y); break;
                case 11: res = mk_bool(&it, x >= y); break;
                default: break;
                }
            }
            if (!res) res = binop(&it, &loc, BINOPS[in->a], l, r);
            PUSH(res);
            break;
        }
        case OP_NEG: {
            Val *x = POP();
            if (x->t == V_INT) {
                if (x->i == LLONG_MIN) rt_fail(&it, &loc, "MORC-R004", "overflow Int pada negasi");
                PUSH(mk_int(&it, -x->i));
            } else if (x->t == V_FLOAT) {
                PUSH(mk_float(&it, -x->f));
            } else {
                rt_fail(&it, &loc, "MORC-T002", "operator '-' tidak didefinisikan untuk %s", tname(x));
            }
            break;
        }
        case OP_NOT: {
            Val *x = POP();
            need_bool(&it, &loc, x, "operand 'not'");
            PUSH(mk_bool(&it, !x->b));
            break;
        }
        case OP_CHKBOOL: need_bool(&it, &loc, stk[sp - 1], CHK_WHAT[in->a]); break;
        case OP_JF_KEEP:
            if (!stk[sp - 1]->b) ip = fr[nfr - 1].f->code + in->a;
            else sp--;
            break;
        case OP_JT_KEEP:
            if (stk[sp - 1]->b) ip = fr[nfr - 1].f->code + in->a;
            else sp--;
            break;
        case OP_JNN:
            if (stk[sp - 1]->t != V_NULL) ip = fr[nfr - 1].f->code + in->a;
            else sp--;
            break;
        case OP_JMP: ip = fr[nfr - 1].f->code + in->a; break;
        case OP_JF: {
            Val *c = POP();
            need_bool(&it, &loc, c, CHK_WHAT[in->b]);
            if (tr) { TRACE_HEAD(); fprintf(tr, "branch        %s -> %s\n", in->b == 4 ? "while" : "if", c->b ? "masuk blok" : "lewati"); }
            if (!c->b) ip = fr[nfr - 1].f->code + in->a;
            break;
        }
        case OP_SHOW: {
            Val *v = POP();
            SB sb = {0};
            fmt_val(v, &sb, 0);
            fwrite(sb.p ? sb.p : "", 1, sb.n, out);
            fputc('\n', out);
            if (tr) { TRACE_HEAD(); fprintf(tr, "show          "); trace_val(tr, v); fputc('\n', tr); fflush(out); }
            free(sb.p);
            break;
        }
        case OP_TAKE: {
            Val *v = POP();
            PUSH(take_value(&it, in->a ? &ploc : &loc, v));
            break;
        }
        case OP_CALL: {
            if (in->a < 1 || (size_t)in->a >= m->nfuncs) rt_fail(&it, &loc, "MORC-R005", "CALL ke fungsi tidak valid");
            const Func *cf = &m->funcs[in->a];
            int argc = in->b;
            if (nfr - 1 >= MAX_DEPTH) rt_fail(&it, &loc, "MORC-R003", "batas kedalaman rekursi (%d) terlampaui", MAX_DEPTH);
            if (argc != cf->nparams || argc > MAX_ARGS) rt_fail(&it, &loc, "MORC-S004", "'%s' butuh %d argumen, diberi %d", cf->name, cf->nparams, argc);
            if (sp + (size_t)cf->nlocals + 1024 > STACK_MAX) rt_fail(&it, &loc, "MORC-R003", "tumpukan VM habis");
            size_t nb = sp - (size_t)argc;
            if (in->c >= 0) {
                const int *pm = m->perms[in->c];
                Val *tmp[MAX_ARGS];
                for (int k = 0; k < argc; k++) tmp[pm[k]] = stk[nb + (size_t)k];
                for (int k = 0; k < argc; k++) stk[nb + (size_t)k] = tmp[k];
            }
            for (int p = 0; p < argc; p++) {
                fl[nb + (size_t)p] = 0;
                if (cf->ptypes[p] >= 0) check_declared(&it, &loc, types[cf->ptypes[p]], &stk[nb + (size_t)p]);
            }
            for (int p = argc; p < cf->nlocals; p++) { stk[nb + (size_t)p] = &UNSET_VAL; fl[nb + (size_t)p] = 0; }
            sp = nb + (size_t)cf->nlocals;
            if (tr) {
                TRACE_HEAD();
                fprintf(tr, "call.enter    %s(", cf->name);
                for (int p = 0; p < argc; p++) { if (p) fputs(", ", tr); trace_val(tr, stk[nb + (size_t)p]); }
                fputs(")\n", tr);
            }
            fr[nfr].f = cf;
            fr[nfr].ret = ip;
            fr[nfr].base = nb;
            nfr++;
            base = nb;
            ip = cf->code;
            break;
        }
        case OP_CONSTRUCT: {
            int argc = in->b;
            if (argc > MAX_ARGS) rt_fail(&it, &loc, "MORC-R003", "terlalu banyak argumen");
            Val *tmp[MAX_ARGS];
            const char *names[MAX_ARGS];
            const Node *exs[MAX_ARGS];
            for (int k = 0; k < argc; k++) { names[k] = NULL; exs[k] = &loc; }
            if (in->c >= 0) {
                const int *pm = m->perms[in->c];
                for (int k = 0; k < argc; k++) tmp[pm[k]] = stk[sp - (size_t)argc + (size_t)k];
            } else {
                for (int k = 0; k < argc; k++) tmp[k] = stk[sp - (size_t)argc + (size_t)k];
            }
            Args a = {tmp, names, (size_t)argc, exs};
            Val *r = construct(&it, &loc, snodes[in->a], &a);
            sp -= (size_t)argc;
            PUSH(r);
            break;
        }
        case OP_CALLB: {
            int argc = in->b;
            if (argc > MAX_ARGS) rt_fail(&it, &loc, "MORC-R003", "terlalu banyak argumen");
            const char *names[MAX_ARGS];
            const Node *exs[MAX_ARGS];
            for (int k = 0; k < argc; k++) { names[k] = NULL; exs[k] = &loc; }
            Args a = {&stk[sp - (size_t)argc], names, (size_t)argc, exs};
            int found;
            Val *r = builtin(&it, &loc, BUILTINS[in->a], &a, &found);
            sp -= (size_t)argc;
            PUSH(r);
            break;
        }
        case OP_FSREAD: {
            Val *p = POP();
            PUSH(fs_read(&it, &loc, p));
            break;
        }
        case OP_RET: {
            if (nfr <= 1) rt_fail(&it, &loc, "MORC-R005", "RET di luar fungsi (bytecode tidak valid)");
            Val *r = POP();
            if (tr) { TRACE_HEAD(); fprintf(tr, "call.exit     %s -> ", fr[nfr - 1].f->name); trace_val(tr, r); fputc('\n', tr); }
            size_t nb = fr[nfr - 1].base;
            ip = fr[nfr - 1].ret;
            nfr--;
            sp = nb;
            base = fr[nfr - 1].base;
            PUSH(r);
            break;
        }
        case OP_CHKRET: check_declared(&it, &loc, types[in->c], &stk[sp - 1]); break;
        case OP_CONTRACT: {
            Val *c = POP();
            need_bool(&it, &loc, c, in->a == 0 ? "prasyarat" : "pascasyarat");
            if (!c->b) {
                if (in->a == 0) rt_fail(&it, &loc, "MORC-C001", "prasyarat (require) gagal");
                rt_fail(&it, &loc, "MORC-C002", "pascasyarat (ensure) gagal pada fungsi '%s'", cv[in->b]->s);
            }
            break;
        }
        case OP_ARRAY: case OP_TUPLE: {
            Val *a = nv(&it, in->op == OP_TUPLE ? V_TUPLE : V_ARR);
            for (int k = 0; k < in->a; k++) seq_push(&it, a, stk[sp - (size_t)in->a + (size_t)k]);
            sp -= (size_t)in->a;
            PUSH(a);
            break;
        }
        case OP_RECORD: {
            Val *r = nv(&it, V_REC);
            for (int k = 0; k < in->a; k++) {
                Val *name = stk[sp - (size_t)in->a * 2 + (size_t)k * 2], *val = stk[sp - (size_t)in->a * 2 + (size_t)k * 2 + 1];
                if (name->t != V_STR) rt_fail(&it, &loc, "MORC-R005", "nama field record bukan string (bytecode tidak valid)");
                if (rec_get(r, name->s)) rt_fail(&it, &loc, "MORC-S002", "field '%s' duplikat", name->s);
                grow(&it, r);
                r->fnames[r->cnt] = name->s;
                r->v[r->cnt++] = val;
            }
            sp -= (size_t)in->a * 2;
            PUSH(r);
            break;
        }
        case OP_MAP: {
            Val *mp = nv(&it, V_MAP);
            for (int k = 0; k < in->a; k++)
                map_put(&it, mp, stk[sp - (size_t)in->a * 2 + (size_t)k * 2], stk[sp - (size_t)in->a * 2 + (size_t)k * 2 + 1]);
            sp -= (size_t)in->a * 2;
            PUSH(mp);
            break;
        }
        case OP_MEMBER: {
            Val *b = POP();
            PUSH(member_get(&it, &loc, b, cv[in->a]->s));
            break;
        }
        case OP_INDEX: {
            Val *ix = POP(), *b = POP();
            iloc.line = in->b;
            iloc.col = in->c;
            PUSH(index_get(&it, &loc, &iloc, b, ix));
            break;
        }
        case OP_SETMEMBER: {
            Val *b = POP(), *v = POP();
            set_member(&it, &loc, b, cv[in->a]->s, v);
            break;
        }
        case OP_SETINDEX: {
            Val *ix = POP(), *b = POP(), *v = POP();
            iloc.line = in->b;
            iloc.col = in->c;
            set_index(&it, &loc, &iloc, b, ix, v);
            break;
        }
        case OP_REPEAT_INIT: {
            Val *v = POP();
            if (v->t != V_INT) rt_fail(&it, &loc, "MORC-T001", "jumlah 'repeat' harus Int, bukan %s", tname(v));
            stk[base + (size_t)in->a] = v;
            stk[base + (size_t)in->a + 1] = mk_int(&it, 0);
            break;
        }
        case OP_REPEAT_NEXT: {
            long long lim = stk[base + (size_t)in->a]->i, cnt = stk[base + (size_t)in->a + 1]->i;
            if (cnt >= lim) ip = fr[nfr - 1].f->code + in->b;
            else {
                stk[base + (size_t)in->a + 1] = mk_int(&it, cnt + 1);
                if (tr) { TRACE_HEAD(); fprintf(tr, "loop.iter     repeat %lld/%lld\n", cnt + 1, lim); }
            }
            break;
        }
        case OP_FOR_INIT: {
            Val *seq = POP();
            if (seq->t != V_ARR && seq->t != V_TUPLE && seq->t != V_MAP)
                rt_fail(&it, &loc, "MORC-T001", "'for' butuh Array, Tuple, atau Map; bukan %s", tname(seq));
            stk[base + (size_t)in->a] = seq;
            stk[base + (size_t)in->a + 1] = mk_int(&it, 0);
            stk[base + (size_t)in->a + 2] = mk_int(&it, (long long)seq->cnt);
            break;
        }
        case OP_FOR_NEXT: {
            Val *seq = stk[base + (size_t)in->a];
            long long idx = stk[base + (size_t)in->a + 1]->i, total = stk[base + (size_t)in->a + 2]->i;
            if (idx >= total || (size_t)idx >= seq->cnt) {
                ip = fr[nfr - 1].f->code + in->b;
                break;
            }
            Val *item = seq->t == V_MAP ? seq->keys[idx] : seq->v[idx];
            item = take_value(&it, in->d ? &ploc : &loc, item);
            stk[base + (size_t)in->c] = item;
            fl[base + (size_t)in->c] = 0;
            stk[base + (size_t)in->a + 1] = mk_int(&it, idx + 1);
            if (tr) { TRACE_HEAD(); fprintf(tr, "loop.iter     for[%lld] = ", idx); trace_val(tr, item); fputc('\n', tr); }
            break;
        }
        case OP_EQRAW: {
            Val *r = POP(), *l = POP();
            PUSH(mk_bool(&it, val_eq(l, r)));
            break;
        }
        case OP_BIND: {
            Val *v = POP();
            stk[base + (size_t)in->a] = v;
            fl[base + (size_t)in->a] = 0;
            break;
        }
        case OP_CONCAT: {
            SB sb = {0};
            for (int k = 0; k < in->a; k++) fmt_val(stk[sp - (size_t)in->a + (size_t)k], &sb, 0);
            sp -= (size_t)in->a;
            Val *s = mk_str(&it, sb.p ? sb.p : "", sb.n);
            free(sb.p);
            PUSH(s);
            break;
        }
        case OP_ENUMNEW: {
            size_t argc = (size_t)in->c;
            Val *r = enum_new(&it, &loc, enodes[in->a], m->enums[in->a].variants[in->b].name, &stk[sp - argc], argc);
            sp -= argc;
            PUSH(r);
            break;
        }
        case OP_ISVARIANT: {
            Val *x = POP();
            const EnumDecl *e = &m->enums[in->a];
            PUSH(mk_bool(&it, x->t == V_ENUM && x->sname && !strcmp(x->sname, e->name) && !strcmp(x->s, e->variants[in->b].name)));
            break;
        }
        case OP_PAYLOAD: {
            Val *x = POP();
            if (x->t != V_ENUM || (size_t)in->a >= x->cnt) rt_fail(&it, &loc, "MORC-R005", "payload enum tidak valid (bytecode rusak)");
            PUSH(x->v[in->a]);
            break;
        }
        case OP_DBOPEN: {
            Val *p = POP();
            PUSH(db_open(&it, &loc, p));
            break;
        }
        case OP_SQL: {
            size_t np = (size_t)in->b;
            const char *names[MAX_ARGS];
            Val *vals[MAX_ARGS];
            if (np > MAX_ARGS) rt_fail(&it, &loc, "MORC-R003", "terlalu banyak parameter SQL");
            Val *dbv = stk[sp - 1 - 2 * np];
            for (size_t k = 0; k < np; k++) {
                Val *nm = stk[sp - 2 * np + 2 * k];
                if (nm->t != V_STR) rt_fail(&it, &loc, "MORC-R005", "nama parameter SQL bukan string (bytecode rusak)");
                names[k] = nm->s;
                vals[k] = stk[sp - 2 * np + 2 * k + 1];
            }
            Val *r = db_exec(&it, &loc, dbv, cv[in->a]->s, names, vals, np);
            sp -= 1 + 2 * np;
            PUSH(r);
            break;
        }
        case OP_DBTX: {
            Val *d = POP();
            db_tx(&it, &loc, d, in->a);
            break;
        }
        case OP_FAIL: rt_fail(&it, &loc, cv[in->a]->s, "%s", cv[in->b]->s);
        case OP_HALT: goto done;
        default: rt_fail(&it, &loc, "MORC-R005", "instruksi bytecode tidak dikenal (%d)", in->op);
        }
    }
done:
    db_close_all(&it);
    if (tr) fprintf(tr, "[%04zu]  program.end    status=%s\n", ++tseq, rc ? "error" : "ok");
    free(stk);
    free(fl);
    free(G);
    free(gfl);
    free(fr);
    arena_free(&ar);
    return rc;
}
