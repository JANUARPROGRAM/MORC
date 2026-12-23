#ifndef MORC_DIAG_H
#define MORC_DIAG_H
#include <stdarg.h>
#include <stddef.h>
#include <stdio.h>

typedef enum { MORC_ERROR, MORC_WARNING } MorcSeverity;

typedef struct {
    char code[16];
    MorcSeverity sev;
    char *msg;
    char *help;
    int line, col, len;
    int file; /* indeks berkas sumber (MorcDiagList.files) */
} MorcDiag;

typedef struct {
    char *name;
    char *src;
    size_t len;
} MorcSrcFile;

typedef struct {
    MorcDiag *v;
    size_t n, cap;
    MorcSrcFile *files; /* berkas 0 = berkas utama */
    size_t nfiles;
    int cur; /* berkas "saat ini": dipakai diag_add* untuk menandai diagnostik baru */
} MorcDiagList;

/* Mendaftarkan berkas 0 (salinan dimiliki daftar ini). `src` boleh NULL. */
void diag_init(MorcDiagList *d, const char *filename, const char *src, size_t srclen);
/* Mendaftarkan berkas tambahan; mengembalikan indeksnya. Tidak mengubah `cur`. */
int diag_add_file(MorcDiagList *d, const char *name, const char *src, size_t len);
void diag_addv(MorcDiagList *d, const char *code, MorcSeverity sev, int line, int col, int len,
               const char *help, const char *fmt, va_list ap);
void diag_add(MorcDiagList *d, const char *code, MorcSeverity sev, int line, int col, int len,
              const char *help, const char *fmt, ...);
int diag_error_count(const MorcDiagList *d);
void diag_render(const MorcDiagList *d, FILE *out);
void diag_free(MorcDiagList *d);
/* Menghapus semua diagnostik yang tercatat (berkas sumber tetap). */
void diag_clear(MorcDiagList *d);

#endif
