#include "morc/bytecode.h"
#include "morc/util.h"
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define MAGIC "MORCBC05"

/* ---------- tulis ---------- */

typedef struct { unsigned char *p; size_t n, cap; } WB;

static void wb_put(WB *w, const void *d, size_t n) {
    if (n > SIZE_MAX / 4 || w->n > SIZE_MAX / 4) { fputs("morc: bytecode terlalu besar\n", stderr); exit(2); }
    if (w->n + n > w->cap) {
        w->cap = morc_grow_cap(w->cap, w->n + n, 256);
        w->p = morc_xrealloc(w->p, w->cap);
    }
    if (n) memcpy(w->p + w->n, d, n);
    w->n += n;
}
static void wb_putc(WB *w, int c) { unsigned char b = (unsigned char)c; wb_put(w, &b, 1); }

static void w32(WB *f, int32_t v) {
    unsigned char b[4] = {(unsigned char)(v & 0xFF), (unsigned char)((v >> 8) & 0xFF), (unsigned char)((v >> 16) & 0xFF),
                          (unsigned char)((v >> 24) & 0xFF)};
    wb_put(f, b, 4);
}
static void w64(WB *f, int64_t v) {
    unsigned char b[8];
    for (int i = 0; i < 8; i++) b[i] = (unsigned char)(((uint64_t)v >> (8 * i)) & 0xFF);
    wb_put(f, b, 8);
}
static void wstr(WB *f, const char *s, size_t n) {
    w32(f, (int32_t)n);
    wb_put(f, s, n);
}
static void wcstr(WB *f, const char *s) { wstr(f, s ? s : "", s ? strlen(s) : 0); }

static int write_wb(const Module *m, WB *f) {
    wb_put(f, MAGIC, 8);
    w32(f, (int32_t)m->nfiles);
    for (size_t i = 0; i < m->nfiles; i++) { wcstr(f, m->file_names[i]); wstr(f, m->file_texts[i], m->file_lens[i]); }
    w32(f, (int32_t)m->nconsts);
    for (size_t i = 0; i < m->nconsts; i++) {
        const Const *k = &m->consts[i];
        wb_putc(f, k->kind);
        if (k->kind == 0) w64(f, k->i);
        else if (k->kind == 1) { int64_t bits; memcpy(&bits, &k->f, 8); w64(f, bits); }
        else wstr(f, k->s, k->n);
    }
    w32(f, (int32_t)m->ntypes);
    for (size_t i = 0; i < m->ntypes; i++) wcstr(f, m->types[i]);
    w32(f, (int32_t)m->nstructs);
    for (size_t i = 0; i < m->nstructs; i++) {
        const StructDecl *s = &m->structs[i];
        wcstr(f, s->name);
        wb_putc(f, s->owned);
        w32(f, s->nfields);
        for (int k = 0; k < s->nfields; k++) { wcstr(f, s->fnames[k]); w32(f, s->ftypes[k]); }
    }
    w32(f, (int32_t)m->nenums);
    for (size_t i = 0; i < m->nenums; i++) {
        const EnumDecl *e = &m->enums[i];
        wcstr(f, e->name);
        w32(f, e->nvariants);
        for (int v = 0; v < e->nvariants; v++) {
            wcstr(f, e->variants[v].name);
            w32(f, e->variants[v].nfields);
            for (int k = 0; k < e->variants[v].nfields; k++) w32(f, e->variants[v].ftypes[k]);
        }
    }
    w32(f, (int32_t)m->nfuncs);
    for (size_t i = 0; i < m->nfuncs; i++) {
        const Func *fn = &m->funcs[i];
        wcstr(f, fn->name);
        w32(f, fn->nparams);
        w32(f, fn->nlocals);
        w32(f, fn->rettype);
        w32(f, fn->line);
        w32(f, fn->col);
        for (int k = 0; k < fn->nparams; k++) w32(f, fn->ptypes[k]);
        w32(f, (int32_t)fn->nslot_names);
        for (size_t k = 0; k < fn->nslot_names; k++) wcstr(f, fn->slot_names[k]);
        w32(f, (int32_t)fn->ncode);
        for (size_t k = 0; k < fn->ncode; k++) {
            const Ins *in = &fn->code[k];
            w32(f, in->op); w32(f, in->a); w32(f, in->b); w32(f, in->c); w32(f, in->d); w32(f, in->line); w32(f, in->col); w32(f, in->file);
        }
    }
    w32(f, (int32_t)m->nperms);
    for (size_t i = 0; i < m->nperms; i++) {
        w32(f, m->perm_len[i]);
        for (int k = 0; k < m->perm_len[i]; k++) w32(f, m->perms[i][k]);
    }
    w32(f, (int32_t)m->nglobals);
    for (size_t i = 0; i < m->nglobals; i++) wcstr(f, m->gnames[i]);
    wcstr(f, m->profile);
    w32(f, (int32_t)m->nallow);
    for (size_t i = 0; i < m->nallow; i++) wcstr(f, m->allow[i]);
    w32(f, (int32_t)m->ndeny);
    for (size_t i = 0; i < m->ndeny; i++) wcstr(f, m->deny[i]);
    return 0;
}

int module_write_mem(const Module *m, unsigned char **buf, size_t *len) {
    WB w = {NULL, 0, 0};
    write_wb(m, &w);
    *buf = w.p;
    *len = w.n;
    return 0;
}

int module_write(const Module *m, FILE *out) {
    unsigned char *b;
    size_t n;
    module_write_mem(m, &b, &n);
    size_t wr = fwrite(b, 1, n, out);
    free(b);
    return wr == n ? 0 : -1;
}

/* ---------- baca ---------- */

typedef struct { const unsigned char *p; size_t n, pos; int bad; } R;

static int r8(R *r) {
    if (r->pos + 1 > r->n) { r->bad = 1; return 0; }
    return r->p[r->pos++];
}
static int32_t r32(R *r) {
    if (r->pos + 4 > r->n) { r->bad = 1; return 0; }
    const unsigned char *b = r->p + r->pos;
    r->pos += 4;
    return (int32_t)((uint32_t)b[0] | ((uint32_t)b[1] << 8) | ((uint32_t)b[2] << 16) | ((uint32_t)b[3] << 24));
}
static int64_t r64(R *r) {
    if (r->pos + 8 > r->n) { r->bad = 1; return 0; }
    uint64_t v = 0;
    for (int i = 0; i < 8; i++) v |= (uint64_t)r->p[r->pos + (size_t)i] << (8 * i);
    r->pos += 8;
    return (int64_t)v;
}
static char *rstr(R *r, size_t *len) {
    int32_t n = r32(r);
    if (r->bad || n < 0 || (size_t)n > r->n - r->pos) { r->bad = 1; return morc_xstrdup(""); }
    char *s = morc_xstrndup((const char *)r->p + r->pos, (size_t)n);
    r->pos += (size_t)n;
    if (len) *len = (size_t)n;
    return s;
}
/* jumlah elemen: tiap elemen minimal `minbytes` byte, jadi dibatasi sisa data */
static int rcount(R *r, size_t minbytes) {
    int32_t n = r32(r);
    if (r->bad || n < 0 || (size_t)n > (r->n - r->pos) / minbytes) { r->bad = 1; return 0; }
    return n;
}

static int validate_indices(const Module *m, char *err, size_t en) {
#define BAD(...) do { snprintf(err, en, __VA_ARGS__); return -1; } while (0)
    if (m->nfuncs == 0) BAD("modul tanpa fungsi <main>");
    for (size_t fi = 0; fi < m->nfuncs; fi++) {
        const Func *f = &m->funcs[fi];
        if (f->nparams < 0 || f->nlocals < f->nparams || f->nlocals > 100000) BAD("fungsi '%s': jumlah slot tidak valid", f->name);
        if (f->rettype >= (int)m->ntypes) BAD("fungsi '%s': tipe kembalian tidak valid", f->name);
        for (int k = 0; k < f->nparams; k++)
            if (f->ptypes[k] < -1 || f->ptypes[k] >= (int)m->ntypes) BAD("fungsi '%s': tipe parameter tidak valid", f->name);
        if (f->ncode == 0 || (f->code[f->ncode - 1].op != OP_RET && f->code[f->ncode - 1].op != OP_HALT && f->code[f->ncode - 1].op != OP_JMP && f->code[f->ncode - 1].op != OP_FAIL))
            BAD("fungsi '%s': tidak diakhiri RET/HALT/JMP", f->name);
        for (size_t k = 0; k < f->ncode; k++) {
            const Ins *in = &f->code[k];
            if (in->op < 0 || in->op >= OP__COUNT) BAD("fungsi '%s': opcode %d tidak dikenal", f->name, in->op);
            if (in->file < 0 || (size_t)in->file >= m->nfiles) BAD("fungsi '%s': indeks berkas sumber tidak valid", f->name);
            /* Penanda eksplisit (bukan nilai -1) agar operan -1 tidak lolos pemeriksaan; semua perbandingan batas
               memakai bentuk tanpa penjumlahan yang dapat overflow. */
            int has_cst = 0, has_jmp = 0, has_slot = 0, glob = 0, typ = -1;
            long long cst = 0, jmp = 0, slot = 0;
            switch (in->op) {
            case OP_CONST: case OP_MEMBER: case OP_SETMEMBER: has_cst = 1; cst = in->a; break;
            case OP_FAIL:
                if (in->a < 0 || (size_t)in->a >= m->nconsts || m->consts[in->a].kind != 2) BAD("FAIL: konstanta kode tidak valid");
                has_cst = 1;
                cst = in->b;
                break;
            case OP_CONTRACT:
                if (in->a != 0 && in->a != 1) BAD("CONTRACT: jenis tidak valid");
                if (in->a == 1) { has_cst = 1; cst = in->b; }
                break;
            case OP_JMP: case OP_JF_KEEP: case OP_JT_KEEP: case OP_JNN: has_jmp = 1; jmp = in->a; break;
            case OP_JF:
                if (in->b < 0 || in->b > 4) BAD("JF: jenis pemeriksaan tidak valid");
                has_jmp = 1;
                jmp = in->a;
                break;
            case OP_REPEAT_NEXT:
                if (in->a < 0 || in->a > f->nlocals - 2) BAD("REPEAT_NEXT: slot tidak valid");
                has_jmp = 1;
                jmp = in->b;
                break;
            case OP_FOR_NEXT:
                if (in->a < 0 || in->a > f->nlocals - 3 || in->c < 0 || in->c >= f->nlocals) BAD("FOR_NEXT: slot tidak valid");
                has_jmp = 1;
                jmp = in->b;
                break;
            case OP_DECL: case OP_STORE: typ = in->c; has_slot = 1; slot = in->a; glob = in->b != 0; break;
            case OP_DECLU: has_slot = 1; slot = in->a; glob = in->b != 0; break;
            case OP_LOAD: case OP_MOVE: has_slot = 1; slot = in->a; glob = in->b != 0; break;
            case OP_CHKRET: if (in->c < 0 || (size_t)in->c >= m->ntypes) BAD("CHKRET: tipe tidak valid"); break;
            case OP_BIN: if (in->a < 0 || in->a > 11) BAD("BIN: operator tidak valid"); break;
            case OP_CHKBOOL: if (in->a < 0 || in->a > 4) BAD("CHKBOOL: jenis tidak valid"); break;
            case OP_CALL: {
                if (in->a < 1 || (size_t)in->a >= m->nfuncs) BAD("CALL: fungsi tidak valid");
                if (in->b != m->funcs[in->a].nparams) BAD("CALL: jumlah argumen tidak cocok");
                if (in->c < -1 || (in->c >= 0 && (size_t)in->c >= m->nperms)) BAD("CALL: tabel permutasi tidak valid");
                if (in->c >= 0 && m->perm_len[in->c] != in->b) BAD("CALL: panjang permutasi tidak cocok");
                break;
            }
            case OP_CONSTRUCT:
                if (in->a < 0 || (size_t)in->a >= m->nstructs) BAD("CONSTRUCT: struct tidak valid");
                if (in->c < -1 || (in->c >= 0 && (size_t)in->c >= m->nperms)) BAD("CONSTRUCT: tabel permutasi tidak valid");
                if (in->b != m->structs[in->a].nfields) BAD("CONSTRUCT: jumlah argumen tidak cocok");
                break;
            case OP_CALLB: if (in->a < 0 || in->a > 5 || in->b < 0 || in->b > 64) BAD("CALLB: tidak valid"); break;
            case OP_ARRAY: case OP_TUPLE: case OP_RECORD: case OP_MAP: case OP_CONCAT:
                if (in->a < 0 || in->a > 100000) BAD("operan jumlah tidak valid");
                break;
            case OP_REPEAT_INIT: if (in->a < 0 || in->a > f->nlocals - 2) BAD("REPEAT: slot tidak valid"); break;
            case OP_FOR_INIT: if (in->a < 0 || in->a > f->nlocals - 3) BAD("FOR: slot tidak valid"); break;
            case OP_BIND: if (in->a < 0 || in->a >= f->nlocals) BAD("BIND: slot tidak valid"); break;
            case OP_ENUMNEW: case OP_ISVARIANT:
                if (in->a < 0 || (size_t)in->a >= m->nenums || in->b < 0 || in->b >= m->enums[in->a].nvariants) BAD("%s: enum/varian tidak valid", op_name(in->op));
                if (in->op == OP_ENUMNEW && in->c != m->enums[in->a].variants[in->b].nfields) BAD("ENUMNEW: jumlah argumen tidak cocok dengan varian");
                break;
            case OP_PAYLOAD: if (in->a < 0 || in->a > 4096) BAD("PAYLOAD: indeks tidak valid"); break;
            case OP_SQL:
                has_cst = 1;
                cst = in->a;
                if (in->b < 0 || in->b > 64) BAD("SQL: jumlah parameter tidak valid");
                break;
            case OP_DBTX: if (in->a != 0 && in->a != 1) BAD("DBTX: operasi tidak valid"); break;
            default: break;
            }
            if (has_cst) {
                if (cst < 0 || (unsigned long long)cst >= m->nconsts) BAD("fungsi '%s': indeks konstanta di luar batas", f->name);
                if (in->op != OP_CONST && m->consts[cst].kind != 2) BAD("fungsi '%s': operan %s harus konstanta string", f->name, op_name(in->op));
            }
            if (has_jmp && (jmp < 0 || (unsigned long long)jmp >= f->ncode)) BAD("fungsi '%s': lompatan di luar kode", f->name);
            if (typ < -1 || (typ >= 0 && (size_t)typ >= m->ntypes)) BAD("indeks tipe di luar batas");
            if (has_slot) {
                if (slot < 0) BAD("slot negatif");
                if (glob ? (unsigned long long)slot >= m->nglobals : slot >= f->nlocals) BAD("fungsi '%s': slot variabel di luar batas", f->name);
            }
            if (in->op == OP_RET && fi == 0) BAD("RET tidak boleh ada di <main>");
            if (in->op == OP_HALT && fi != 0) BAD("HALT hanya boleh ada di <main>");
        }
    }
    for (size_t i = 0; i < m->nperms; i++)
        for (int k = 0; k < m->perm_len[i]; k++)
            if (m->perms[i][k] < 0 || m->perms[i][k] >= m->perm_len[i]) BAD("tabel permutasi tidak valid");
    for (size_t i = 0; i < m->nenums; i++)
        for (int v = 0; v < m->enums[i].nvariants; v++)
            for (int k = 0; k < m->enums[i].variants[v].nfields; k++)
                if (m->enums[i].variants[v].ftypes[k] < 0 || (size_t)m->enums[i].variants[v].ftypes[k] >= m->ntypes) BAD("tipe payload enum tidak valid");
    for (size_t i = 0; i < m->nstructs; i++)
        for (int k = 0; k < m->structs[i].nfields; k++)
            if (m->structs[i].ftypes[k] < 0 || (size_t)m->structs[i].ftypes[k] >= m->ntypes) BAD("tipe field struct tidak valid");
    return 0;
#undef BAD
}

/* ---------- verifikasi kedalaman tumpukan ---------- */

static void effect(const Ins *in, int *pop, int *push) {
    *pop = 0;
    *push = 0;
    switch (in->op) {
    case OP_CONST: case OP_NULL: case OP_TRUE: case OP_FALSE: case OP_LOAD: case OP_MOVE: *push = 1; break;
    case OP_POP: case OP_DECL: case OP_STORE: case OP_SHOW: case OP_CONTRACT: case OP_JF: case OP_REPEAT_INIT:
    case OP_FOR_INIT: case OP_BIND: *pop = 1; break;
    case OP_BIN: case OP_EQRAW: case OP_INDEX: *pop = 2; *push = 1; break;
    case OP_NEG: case OP_NOT: case OP_CHKBOOL: case OP_TAKE: case OP_FSREAD: case OP_CHKRET: case OP_MEMBER: *pop = 1; *push = 1; break;
    case OP_CALL: case OP_CONSTRUCT: case OP_CALLB: *pop = in->b; *push = 1; break;
    case OP_ARRAY: case OP_TUPLE: case OP_CONCAT: *pop = in->a; *push = 1; break;
    case OP_RECORD: case OP_MAP: *pop = 2 * in->a; *push = 1; break;
    case OP_ENUMNEW: *pop = in->c; *push = 1; break;
    case OP_DBOPEN: *pop = 1; *push = 1; break;
    case OP_SQL: *pop = 1 + 2 * in->b; *push = 1; break;
    case OP_DBTX: *pop = 1; break;
    case OP_ISVARIANT: case OP_PAYLOAD: *pop = 1; *push = 1; break;
    case OP_SETINDEX: *pop = 3; break;
    case OP_SETMEMBER: *pop = 2; break;
    case OP_JF_KEEP: case OP_JT_KEEP: case OP_JNN: *pop = 1; break; /* jalur lompat: kedalaman tetap (ditangani khusus) */
    default: break;
    }
}

static int verify_func(const Func *f, char *err, size_t en) {
#define BAD(...) do { snprintf(err, en, __VA_ARGS__); free(depth); free(work); return -1; } while (0)
    int *depth = morc_xmalloc(f->ncode * sizeof *depth);
    size_t *work = morc_xmalloc((f->ncode + 1) * sizeof *work);
    size_t nw = 0;
    for (size_t i = 0; i < f->ncode; i++) depth[i] = -1;
    depth[0] = 0;
    work[nw++] = 0;
    while (nw) {
        size_t pc = work[--nw];
        int d = depth[pc];
        for (;;) {
            const Ins *in = &f->code[pc];
            int pop, push;
            effect(in, &pop, &push);
            if (pop < 0 || d < pop) BAD("fungsi '%s' @%zu: %s butuh %d nilai di tumpukan, hanya ada %d", f->name, pc, op_name(in->op), pop, d);
            int nd = d - pop + push;
            if (nd > 4096) BAD("fungsi '%s' @%zu: tumpukan terlalu dalam", f->name, pc);
            int keep_jump = in->op == OP_JF_KEEP || in->op == OP_JT_KEEP || in->op == OP_JNN;
            size_t tgt = (size_t)-1;
            int tgt_depth = nd;
            if (in->op == OP_JMP || in->op == OP_JF || keep_jump) { tgt = (size_t)in->a; if (keep_jump) tgt_depth = d; }
            if (in->op == OP_REPEAT_NEXT || in->op == OP_FOR_NEXT) tgt = (size_t)in->b;
            if (in->op == OP_RET) { if (d != 1) BAD("fungsi '%s' @%zu: RET dengan kedalaman tumpukan %d (harus 1)", f->name, pc, d); break; }
            if (in->op == OP_HALT) { if (d != 0) BAD("fungsi '%s' @%zu: HALT dengan kedalaman tumpukan %d (harus 0)", f->name, pc, d); break; }
            if (in->op == OP_FAIL) break;
            if (tgt != (size_t)-1) {
                if (depth[tgt] == -1) { depth[tgt] = tgt_depth; work[nw++] = tgt; }
                else if (depth[tgt] != tgt_depth) BAD("fungsi '%s': kedalaman tumpukan tidak konsisten di @%zu (%d vs %d)", f->name, tgt, depth[tgt], tgt_depth);
            }
            if (in->op == OP_JMP) break;
            pc++;
            if (pc >= f->ncode) BAD("fungsi '%s': kode jatuh melewati akhir tanpa RET/HALT", f->name);
            if (depth[pc] == -1) { depth[pc] = nd; d = nd; }
            else { if (depth[pc] != nd) BAD("fungsi '%s': kedalaman tumpukan tidak konsisten di @%zu (%d vs %d)", f->name, pc, depth[pc], nd); break; }
        }
    }
    free(depth);
    free(work);
    return 0;
#undef BAD
}

int module_verify(const Module *m, char *err, size_t en) {
    if (validate_indices(m, err, en) != 0) return -1;
    for (size_t i = 0; i < m->nfuncs; i++)
        if (verify_func(&m->funcs[i], err, en) != 0) return -1;
    return 0;
}

Module *module_read(const unsigned char *buf, size_t len, char *err, size_t en) {
    R r = {buf, len, 0, 0};
    if (len < 8 || memcmp(buf, MAGIC, 8) != 0) { snprintf(err, en, "bukan berkas bytecode MORC (magic tidak cocok)"); return NULL; }
    r.pos = 8;
    Module *m = module_new();
    int nf = rcount(&r, 8);
    m->file_names = morc_xmalloc((size_t)(nf + 1) * sizeof *m->file_names);
    m->file_texts = morc_xmalloc((size_t)(nf + 1) * sizeof *m->file_texts);
    m->file_lens = morc_xmalloc((size_t)(nf + 1) * sizeof *m->file_lens);
    for (int i = 0; i < nf && !r.bad; i++) {
        m->file_names[m->nfiles] = rstr(&r, NULL);
        m->file_texts[m->nfiles] = rstr(&r, &m->file_lens[m->nfiles]);
        m->nfiles++;
    }

    int n = rcount(&r, 1);
    m->consts = morc_xmalloc((size_t)(n + 1) * sizeof *m->consts);
    for (int i = 0; i < n && !r.bad; i++) {
        Const *k = &m->consts[m->nconsts++];
        memset(k, 0, sizeof *k);
        k->kind = r8(&r);
        if (k->kind == 0) k->i = r64(&r);
        else if (k->kind == 1) { int64_t bits = r64(&r); memcpy(&k->f, &bits, 8); }
        else if (k->kind == 2) k->s = rstr(&r, &k->n);
        else r.bad = 1;
    }
    m->ccap = m->nconsts;
    n = rcount(&r, 4);
    m->types = morc_xmalloc((size_t)(n + 1) * sizeof *m->types);
    for (int i = 0; i < n && !r.bad; i++) m->types[m->ntypes++] = rstr(&r, NULL);
    n = rcount(&r, 9);
    m->structs = morc_xmalloc((size_t)(n + 1) * sizeof *m->structs);
    for (int i = 0; i < n && !r.bad; i++) {
        StructDecl *s = &m->structs[m->nstructs++];
        memset(s, 0, sizeof *s);
        s->name = rstr(&r, NULL);
        s->owned = r8(&r);
        s->nfields = rcount(&r, 8);
        s->fnames = morc_xmalloc((size_t)(s->nfields + 1) * sizeof *s->fnames);
        s->ftypes = morc_xmalloc((size_t)(s->nfields + 1) * sizeof *s->ftypes);
        for (int k = 0; k < s->nfields; k++) s->fnames[k] = NULL;
        for (int k = 0; k < s->nfields && !r.bad; k++) { s->fnames[k] = rstr(&r, NULL); s->ftypes[k] = r32(&r); }
        if (r.bad) for (int k = 0; k < s->nfields; k++) if (!s->fnames[k]) s->fnames[k] = morc_xstrdup("");
    }
    n = rcount(&r, 8);
    m->enums = morc_xmalloc((size_t)(n + 1) * sizeof *m->enums);
    for (int i = 0; i < n && !r.bad; i++) {
        EnumDecl *e = &m->enums[m->nenums++];
        memset(e, 0, sizeof *e);
        e->name = rstr(&r, NULL);
        int nv = rcount(&r, 8);
        e->variants = morc_xmalloc((size_t)(nv + 1) * sizeof *e->variants);
        for (int v = 0; v < nv && !r.bad; v++) {
            VariantDecl *vd = &e->variants[e->nvariants++];
            memset(vd, 0, sizeof *vd);
            vd->name = rstr(&r, NULL);
            int nf2 = rcount(&r, 4);
            vd->ftypes = morc_xmalloc((size_t)(nf2 + 1) * sizeof *vd->ftypes);
            for (int k = 0; k < nf2 && !r.bad; k++) vd->ftypes[vd->nfields++] = r32(&r);
        }
    }
    m->ecap = m->nenums;
    n = rcount(&r, 28);
    m->funcs = morc_xmalloc((size_t)(n + 1) * sizeof *m->funcs);
    for (int i = 0; i < n && !r.bad; i++) {
        Func *f = &m->funcs[m->nfuncs++];
        memset(f, 0, sizeof *f);
        f->name = rstr(&r, NULL);
        f->nparams = r32(&r);
        f->nlocals = r32(&r);
        f->rettype = r32(&r);
        f->line = r32(&r);
        f->col = r32(&r);
        if (r.bad || f->nparams < 0 || (size_t)f->nparams > (r.n - r.pos) / 4) { r.bad = 1; f->ptypes = morc_xmalloc(sizeof *f->ptypes); break; }
        f->ptypes = morc_xmalloc((size_t)(f->nparams + 1) * sizeof *f->ptypes);
        for (int k = 0; k < f->nparams; k++) f->ptypes[k] = r32(&r);
        int ns = rcount(&r, 4);
        f->slot_names = morc_xmalloc((size_t)(ns + 1) * sizeof *f->slot_names);
        for (int k = 0; k < ns && !r.bad; k++) f->slot_names[f->nslot_names++] = rstr(&r, NULL);
        f->slot_cap = f->nslot_names;
        int nc = rcount(&r, 32);
        f->code = morc_xmalloc((size_t)(nc + 1) * sizeof *f->code);
        for (int k = 0; k < nc && !r.bad; k++) {
            Ins *in = &f->code[f->ncode++];
            in->op = r32(&r); in->a = r32(&r); in->b = r32(&r); in->c = r32(&r); in->d = r32(&r); in->line = r32(&r); in->col = r32(&r); in->file = r32(&r);
        }
        f->cap = f->ncode;
    }
    m->fcap = m->nfuncs;
    n = rcount(&r, 4);
    m->perms = morc_xmalloc((size_t)(n + 1) * sizeof *m->perms);
    m->perm_len = morc_xmalloc((size_t)(n + 1) * sizeof *m->perm_len);
    for (int i = 0; i < n && !r.bad; i++) {
        int pl = rcount(&r, 4);
        m->perms[m->nperms] = morc_xmalloc((size_t)(pl + 1) * sizeof(int));
        m->perm_len[m->nperms] = 0;
        for (int k = 0; k < pl && !r.bad; k++) m->perms[m->nperms][m->perm_len[m->nperms]++] = r32(&r);
        m->nperms++;
    }
    m->pcap = m->nperms;
    n = rcount(&r, 4);
    m->gnames = morc_xmalloc((size_t)(n + 1) * sizeof *m->gnames);
    for (int i = 0; i < n && !r.bad; i++) m->gnames[m->nglobals++] = rstr(&r, NULL);
    m->gcap = m->nglobals;
    char *prof = rstr(&r, NULL);
    snprintf(m->profile, sizeof m->profile, "%s", prof);
    free(prof);
    n = rcount(&r, 4);
    m->allow = morc_xmalloc((size_t)(n + 1) * sizeof *m->allow);
    for (int i = 0; i < n && !r.bad; i++) m->allow[m->nallow++] = rstr(&r, NULL);
    m->aacap = m->nallow;
    n = rcount(&r, 4);
    m->deny = morc_xmalloc((size_t)(n + 1) * sizeof *m->deny);
    for (int i = 0; i < n && !r.bad; i++) m->deny[m->ndeny++] = rstr(&r, NULL);
    m->dcap = m->ndeny;

    if (r.bad || r.pos != r.n) {
        snprintf(err, en, r.bad ? "berkas bytecode terpotong atau rusak" : "data berlebih di akhir berkas bytecode");
        module_free(m);
        return NULL;
    }
    if (module_verify(m, err, en) != 0) {
        module_free(m);
        return NULL;
    }
    return m;
}

/* ---------- disassembler ---------- */

void module_disasm(const Module *m, FILE *out) {
    fprintf(out, "; profil: %s  global: %zu  konstanta: %zu  tipe: %zu  struct: %zu\n", m->profile, m->nglobals, m->nconsts, m->ntypes, m->nstructs);
    for (size_t i = 0; i < m->nfiles; i++) fprintf(out, "; berkas[%zu] = %s\n", i, m->file_names[i]);
    for (size_t g = 0; g < m->nglobals; g++) fprintf(out, ";   global[%zu] = %s\n", g, m->gnames[g]);
    for (size_t fi = 0; fi < m->nfuncs; fi++) {
        const Func *f = &m->funcs[fi];
        fprintf(out, "\nfungsi #%zu %s  (param=%d, slot=%d, baris %d)\n", fi, f->name, f->nparams, f->nlocals, f->line);
        for (size_t k = 0; k < f->ncode; k++) {
            const Ins *in = &f->code[k];
            fprintf(out, "  %04zu  %-12s a=%-4d b=%-4d c=%-4d d=%-2d", k, op_name(in->op), in->a, in->b, in->c, in->d);
            switch (in->op) {
            case OP_CONST: case OP_MEMBER: case OP_SETMEMBER:
                if (in->a >= 0 && (size_t)in->a < m->nconsts) {
                    const Const *c = &m->consts[in->a];
                    if (c->kind == 0) fprintf(out, "  ; %lld", c->i);
                    else if (c->kind == 1) fprintf(out, "  ; %g", c->f);
                    else fprintf(out, "  ; \"%s\"", c->s);
                }
                break;
            case OP_LOAD: case OP_MOVE: case OP_DECL: case OP_DECLU: case OP_STORE:
                if (in->b) { if ((size_t)in->a < m->nglobals) fprintf(out, "  ; global %s", m->gnames[in->a]); }
                else if ((size_t)in->a < f->nslot_names) fprintf(out, "  ; %s", f->slot_names[in->a]);
                break;
            case OP_CALL: if (in->a >= 0 && (size_t)in->a < m->nfuncs) fprintf(out, "  ; %s", m->funcs[in->a].name); break;
            case OP_CONSTRUCT: if (in->a >= 0 && (size_t)in->a < m->nstructs) fprintf(out, "  ; %s", m->structs[in->a].name); break;
            case OP_ENUMNEW: case OP_ISVARIANT:
                if (in->a >= 0 && (size_t)in->a < m->nenums && in->b >= 0 && in->b < m->enums[in->a].nvariants)
                    fprintf(out, "  ; %s.%s", m->enums[in->a].name, m->enums[in->a].variants[in->b].name);
                break;
            case OP_CALLB: {
                static const char *B[] = {"len", "push", "range", "to_string", "to_float", "to_int"};
                if (in->a >= 0 && in->a < 6) fprintf(out, "  ; %s", B[in->a]);
                break;
            }
            case OP_BIN: {
                static const char *T[] = {"+", "-", "*", "/", "//", "%", "==", "!=", "<", "<=", ">", ">="};
                if (in->a >= 0 && in->a < 12) fprintf(out, "  ; %s", T[in->a]);
                break;
            }
            default: break;
            }
            if (in->line) fprintf(out, "   @%d:%d", in->line, in->col);
            if (in->file && (size_t)in->file < m->nfiles) fprintf(out, " [berkas %d]", in->file);
            fputc('\n', out);
        }
    }
}
