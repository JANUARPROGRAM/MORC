#ifndef MORC_INTERP_H
#define MORC_INTERP_H
#include "morc/ast.h"
#include "morc/diag.h"
#include <stdio.h>

/* Interpreter pohon-AST (tahap eksekusi pertama).
   Menjalankan program; keluaran `show` ke `out`. Kesalahan runtime dicatat di `dl`.
   Mengembalikan 0 bila sukses, 1 bila ada kesalahan runtime. */
int interp_run(const Node *program, MorcDiagList *dl, FILE *out);

#endif
