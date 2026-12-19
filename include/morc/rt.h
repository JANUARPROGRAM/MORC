#ifndef MORC_RT_H
#define MORC_RT_H
/* Runtime bersama untuk interpreter pohon-AST dan bytecode VM:
   representasi nilai, aritmetika, indeks/anggota, pemeriksaan tipe, izin, dan builtin. */
#include "morc/ast.h"
#include "morc/diag.h"
#include <setjmp.h>
#include <stdio.h>

typedef enum { V_UNSET, V_NULL, V_INT, V_FLOAT, V_BOOL, V_STR, V_ARR, V_TUPLE, V_REC, V_MAP, V_ENUM, V_DB } VT;
typedef struct Val Val;
struct Val {
    VT t;
    long long i;
    double f;
    int b;
    char *s;
    size_t n;
    Val **v;       /* ARR/TUPLE: item; MAP/REC: nilai */
    Val **keys;    /* MAP */
    char **fnames; /* REC */
    size_t cnt, cap;
    const char *sname;
    int owned;
    void *ptr; /* V_DB: koneksi database */
};

struct Scope;
typedef struct {
    MorcArena *ar;
    MorcDiagList *dl;
    FILE *out;
    jmp_buf jb;
    struct Scope *globals;
    NodeVec funcs, structs, enums, allow, deny;
    char profile[16];
    int depth;
    Val *ret;
    const Node *sig;
    void *conns; /* daftar koneksi database terbuka (ditutup saat program selesai) */
} I;

typedef struct { char *p; size_t n, cap; } SB;
typedef struct { Val **v; const char **names; size_t n; const Node **exprs; } Args;

_Noreturn void rt_fail(I *it, const Node *n, const char *code, const char *fmt, ...);

Val *nv(I *it, VT t);
Val *mk_int(I *it, long long x);
Val *mk_float(I *it, double x);
Val *mk_bool(I *it, int x);
Val *mk_null(I *it);
Val *mk_str(I *it, const char *s, size_t n);
void grow(I *it, Val *x);
void seq_push(I *it, Val *a, Val *x);
const char *tname(const Val *v);

void sb_add(SB *b, const char *s, size_t n);
void sb_str(SB *b, const char *s);
void fmt_val(const Val *v, SB *b, int quote);

int val_eq(const Val *a, const Val *b);
Val *val_copy(I *it, const Val *v);
Val *take_value(I *it, const Node *expr, Val *v);

const Node *find_struct(I *it, const char *name);
const Node *find_enum(I *it, const char *name);
/* Membuat nilai varian enum `variant` dari deklarasi `ed` (memeriksa jumlah dan tipe payload). */
Val *enum_new(I *it, const Node *at, const Node *ed, const char *variant, Val **args, size_t n);
void check_declared(I *it, const Node *at, const Node *ty, Val **pv);
void perm_check(I *it, const Node *at, const char *perm);
void need_bool(I *it, const Node *at, const Val *v, const char *what);

Val *binop(I *it, const Node *n, const char *op, Val *l, Val *r);
Val *member_get(I *it, const Node *at, Val *b, const char *name);
Val *index_get(I *it, const Node *at, const Node *at_idx, Val *b, Val *ix);
void set_member(I *it, const Node *at, Val *b, const char *name, Val *val);
void set_index(I *it, const Node *at, const Node *at_idx, Val *b, Val *ix, Val *val);
Val *map_find(const Val *m, const Val *k);
void map_put(I *it, Val *m, Val *k, Val *v);
Val *rec_get(const Val *r, const char *name);

Val *builtin(I *it, const Node *call, const char *name, Args *a, int *found);
Val *construct(I *it, const Node *call, const Node *st, Args *a);
Val *fs_read(I *it, const Node *at, Val *path);

/* Database (SQLite). Hasil SELECT = Array berisi record; DML = jumlah baris terdampak (Int). */
Val *db_open(I *it, const Node *at, Val *path);
Val *db_exec(I *it, const Node *at, Val *db, const char *sql, const char **pnames, Val **pvals, size_t np);
void db_tx(I *it, const Node *at, Val *db, int op); /* 0 = BEGIN, 1 = COMMIT */
void db_close_all(I *it);

#endif
