#ifndef MORC_IMPORTS_H
#define MORC_IMPORTS_H
#include "morc/ast.h"
#include "morc/diag.h"

/* Memuat semua modul yang di-import (rekursif), memberi awalan nama modul pada deklarasi tingkat atas modul
   yang diimpor ("modul.nama"), menulis ulang rujukan "alias.nama", lalu menggabungkan semuanya menjadi SATU Program:
   direktif keamanan berkas utama, isi modul (dependensi lebih dulu, tiap modul sekali), lalu isi berkas utama.
   Berkas yang dimuat didaftarkan ke `dl` (diag_add_file). Kesalahan dicatat di `dl`; mengembalikan NULL bila gagal. */
Node *resolve_imports(Node *main_prog, const char *main_path, MorcDiagList *dl, MorcArena *ar);

#endif
