#ifndef MORC_LIMITS_H
#define MORC_LIMITS_H
#include <stddef.h>

/* Batas resource bawaan (dapat diubah lewat variabel lingkungan; nilai tak valid/nol diabaikan). */
#define MORC_DEFAULT_MAX_SOURCE        ((size_t)64u << 20)   /* satu berkas sumber (MORC_MAX_SOURCE) */
#define MORC_DEFAULT_MAX_IMPORT_TOTAL  ((size_t)256u << 20)  /* total semua modul yang diimpor (MORC_MAX_IMPORT_TOTAL) */
#define MORC_DEFAULT_MAX_BYTECODE      ((size_t)256u << 20)  /* berkas .morcb / executable mandiri (MORC_MAX_BYTECODE) */
#define MORC_DEFAULT_MAX_DB_ROWS       ((size_t)100000)      /* baris hasil satu query (MORC_MAX_DB_ROWS) */
#define MORC_DEFAULT_MAX_DB_BYTES      ((size_t)64u << 20)   /* ukuran hasil satu query (MORC_MAX_DB_BYTES) */
#define MORC_DEFAULT_MAX_RANGE         ((size_t)1000000)     /* elemen range(a, b) (MORC_MAX_RANGE) */

/* Membaca batas dari variabel lingkungan `name` (angka desimal > 0); selain itu mengembalikan `def`. */
size_t morc_env_limit(const char *name, size_t def);

#endif
