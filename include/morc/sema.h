#ifndef MORC_SEMA_H
#define MORC_SEMA_H
#include "morc/ast.h"
#include "morc/diag.h"

/* Analisis semantik statis: resolusi nama, type checking bertahap (gradual typing),
   pemeriksaan izin statis. Semua kesalahan ditambahkan ke `dl` (diurutkan menurut posisi).
   Mengembalikan jumlah kesalahan baru. */
int sema_check(const Node *program, MorcDiagList *dl);

#endif
