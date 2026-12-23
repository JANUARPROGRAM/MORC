#define _POSIX_C_SOURCE 200809L
/* Uji ketahanan verifier + VM terhadap operan ekstrem.
   Untuk tiap instruksi pada tiap berkas .morcb: set tiap operan ke nilai ekstrem (INT_MIN, -1, 0, INT_MAX, ...),
   panggil module_verify (tidak boleh crash / UB), dan jalankan mutan yang lolos verifier dengan batas langkah.
   Dijalankan dengan ASan + UBSan di CI. Pemakaian: verify_extremes <berkas.morcb>... */
#include "morc/bytecode.h"
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned char *slurp(const char *path, size_t *n) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    size_t cap = 1 << 16, len = 0, r;
    unsigned char *b = malloc(cap);
    while ((r = fread(b + len, 1, cap - len, f)) > 0) {
        len += r;
        if (len == cap) { cap *= 2; b = realloc(b, cap); }
    }
    fclose(f);
    *n = len;
    return b;
}

int main(int argc, char **argv) {
    static const int vals[] = {INT_MIN, INT_MIN + 1, -65537, -2, -1, 0, 1, 2, 3, 4, 63, 64, 65, 255, 4096, 65535, 65536,
                               100000, 100001, INT_MAX / 2, INT_MAX - 2, INT_MAX - 1, INT_MAX};
    const size_t nvals = sizeof vals / sizeof *vals;
    unsigned long total = 0, passed_verify = 0, executed = 0;
    unsigned long max_exec = getenv("MORC_UNIT_MAX_EXEC") ? strtoul(getenv("MORC_UNIT_MAX_EXEC"), NULL, 10) : 4000;
    setenv("MORC_MAX_RANGE", "1000", 1);
    FILE *devnull = fopen("/dev/null", "w");
    if (!devnull) devnull = stdout;

    for (int ai = 1; ai < argc; ai++) {
        size_t len;
        unsigned char *buf = slurp(argv[ai], &len);
        if (!buf) { fprintf(stderr, "tidak dapat membaca %s\n", argv[ai]); return 2; }
        char err[256];
        Module *m = module_read(buf, len, err, sizeof err);
        free(buf);
        if (!m) { fprintf(stderr, "%s: seed tidak valid: %s\n", argv[ai], err); return 2; }
        unsigned long stride_counter = 0;
        for (size_t fi = 0; fi < m->nfuncs; fi++) {
            Func *f = &m->funcs[fi];
            for (size_t k = 0; k < f->ncode; k++) {
                Ins *in = &f->code[k];
                Ins orig = *in;
                int *fields[] = {&in->op, &in->a, &in->b, &in->c, &in->d, &in->file};
                for (size_t fl = 0; fl < sizeof fields / sizeof *fields; fl++) {
                    for (size_t vi = 0; vi < nvals + (fl == 0 ? OP__COUNT : 0); vi++) {
                        int v = vi < nvals ? vals[vi] : (int)(vi - nvals); /* untuk op: semua opcode sah juga */
                        *fields[fl] = v;
                        total++;
                        char verr[256];
                        if (module_verify(m, verr, sizeof verr) == 0) {
                            passed_verify++;
                            if (executed < max_exec && (stride_counter++ % 7) == 0) {
                                MorcDiagList dl;
                                diag_init(&dl, "mutan", NULL, 0);
                                VmOptions vo = {NULL, 20000};
                                (void)vm_run_ex(m, &dl, devnull, &vo);
                                diag_free(&dl);
                                executed++;
                            }
                        }
                        *in = orig;
                    }
                }
            }
        }
        module_free(m);
    }
    printf("verify_extremes: %lu mutan diverifikasi, %lu lolos verifier, %lu dieksekusi (batas langkah) — tanpa crash/UB\n", total, passed_verify, executed);
    return 0;
}
