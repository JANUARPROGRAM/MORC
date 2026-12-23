#ifndef MORC_BYTECODE_H
#define MORC_BYTECODE_H
#include "morc/ast.h"
#include "morc/diag.h"
#include <stdio.h>

/* Mesin tumpukan (stack machine). Operan: a, b, c, d; line/col untuk lokasi diagnostik. */
#define MORC_OPS(X) \
    X(NOP) X(CONST) X(NULL) X(TRUE) X(FALSE) X(POP) X(LOAD) X(MOVE) X(DECL) X(DECLU) X(STORE) \
    X(BIN) X(NEG) X(NOT) X(CHKBOOL) X(JF_KEEP) X(JT_KEEP) X(JNN) X(JMP) X(JF) X(SHOW) X(TAKE) \
    X(CALL) X(CONSTRUCT) X(CALLB) X(FSREAD) X(RET) X(CHKRET) X(CONTRACT) X(ARRAY) X(TUPLE) \
    X(RECORD) X(MAP) X(INDEX) X(MEMBER) X(SETINDEX) X(SETMEMBER) X(REPEAT_INIT) X(REPEAT_NEXT) \
    X(FOR_INIT) X(FOR_NEXT) X(EQRAW) X(BIND) X(CONCAT) X(ENUMNEW) X(ISVARIANT) X(PAYLOAD) X(DBOPEN) X(SQL) X(DBTX) X(FAIL) X(HALT)

typedef enum {
#define X(n) OP_##n,
    MORC_OPS(X)
#undef X
    OP__COUNT
} Op;

typedef struct { int op, a, b, c, d, line, col, file; } Ins;

typedef struct { int kind; long long i; double f; char *s; size_t n; } Const; /* 0 Int, 1 Float, 2 String */
typedef struct { char *name; int owned, nfields; char **fnames; int *ftypes; } StructDecl;
typedef struct { char *name; int nfields; int *ftypes; } VariantDecl;
typedef struct { char *name; int nvariants; VariantDecl *variants; } EnumDecl;
typedef struct {
    char *name;
    int nparams, nlocals;
    Ins *code;
    size_t ncode, cap;
    char **slot_names;
    size_t nslot_names, slot_cap;
    int *ptypes; /* indeks tipe parameter, -1 = tanpa anotasi */
    int rettype;
    int line, col;
} Func;

typedef struct {
    Const *consts; size_t nconsts, ccap;
    char **types; size_t ntypes, tcap;
    StructDecl *structs; size_t nstructs, scap;
    EnumDecl *enums; size_t nenums, ecap;
    Func *funcs; size_t nfuncs, fcap; /* funcs[0] = <main> */
    int **perms; int *perm_len; size_t nperms, pcap;
    char **gnames; size_t nglobals, gcap;
    char profile[16];
    char **allow; size_t nallow, aacap;
    char **deny; size_t ndeny, dcap;
    /* berkas sumber (0 = utama); teks ikut tertanam agar diagnostik runtime menampilkan potongan baris */
    char **file_names;
    char **file_texts;
    size_t *file_lens;
    size_t nfiles;
} Module;

Module *module_new(void);
void module_free(Module *m);
/* Asumsi: program sudah lolos sema_check. */
Module *compile_program(const Node *program, const MorcDiagList *files);
/* Verifikasi struktural: indeks, lompatan, dan keseimbangan tumpukan. 0 = ok, -1 = salah (pesan di err). */
int module_verify(const Module *m, char *err, size_t errn);
int module_write(const Module *m, FILE *out);
/* Menulis ke buffer memori yang dialokasikan (bebaskan dengan free). */
int module_write_mem(const Module *m, unsigned char **buf, size_t *len);
Module *module_read(const unsigned char *buf, size_t len, char *err, size_t errn);
void module_disasm(const Module *m, FILE *out);
const char *op_name(int op);
typedef struct {
    FILE *trace;                    /* bila tidak NULL: cetak peristiwa eksekusi (mode --debug) */
    unsigned long long max_steps;   /* 0 = tanpa batas; selain itu berhenti dengan MORC-R003 setelah N instruksi */
} VmOptions;

/* Menjalankan modul. Mengembalikan 0 sukses, 1 kesalahan runtime, 2 modul rusak. */
int vm_run_ex(const Module *m, MorcDiagList *dl, FILE *out, const VmOptions *opt);
int vm_run(const Module *m, MorcDiagList *dl, FILE *out);

#endif
