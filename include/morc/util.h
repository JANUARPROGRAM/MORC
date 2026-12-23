#ifndef MORC_UTIL_H
#define MORC_UTIL_H
#include <stddef.h>

void *morc_xmalloc(size_t n);
void *morc_xrealloc(void *p, size_t n);
char *morc_xstrdup(const char *s);
char *morc_xstrndup(const char *s, size_t n);

/* Alokasi ulang larik `n` elemen berukuran `size` dengan pemeriksaan overflow perkalian. */
void *morc_xrealloc_array(void *p, size_t n, size_t size);
/* Kapasitas berikutnya (penggandaan) agar muat `need`; berhenti dengan pesan bila akan overflow. */
size_t morc_grow_cap(size_t cap, size_t need, size_t min_cap);

/* Membaca seluruh berkas ke buffer berakhiran NUL dengan batas ukuran `max` (byte).
   Mengembalikan buffer (bebaskan dengan free) atau NULL dengan *err:
   1 = tidak dapat dibuka, 2 = melebihi batas, 3 = kehabisan memori, 4 = galat baca. Berkas ditutup di semua jalur. */
unsigned char *morc_read_file_limited(const char *path, size_t max, size_t *len, int *err);

#endif
