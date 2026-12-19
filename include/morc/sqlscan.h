#ifndef MORC_SQLSCAN_H
#define MORC_SQLSCAN_H
#include <stddef.h>

/* Memindai teks SQL dan mengumpulkan nama parameter bernama `:nama` (unik, urutan kemunculan pertama).
   String '...', "...", [...], `...`, komentar -- dan komentar blok diabaikan.
   Mengembalikan 0 bila ok. Mengembalikan -1 bila ada gaya parameter yang tidak didukung (?, ?NNN, @x, $x);
   `*bad_off` diisi offset karakter itu. `*names` harus dibebaskan dengan sql_free_params. */
int sql_scan_params(const char *sql, char ***names, size_t *n, size_t *bad_off);
void sql_free_params(char **names, size_t n);

#endif
