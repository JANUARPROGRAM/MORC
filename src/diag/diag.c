#include "morc/diag.h"
#include "morc/util.h"
#include <stdlib.h>
#include <string.h>

/* Saran standar per kode (sinkron dengan docs/ERROR_CODES.md). */
static const struct { const char *code, *help; } HELP[] = {
    {"MORC-L001", "gunakan 4 spasi"},
    {"MORC-L002", "tambahkan \" penutup"},
    {"MORC-L003", "hapus atau escape karakter"},
    {"MORC-L004", "samakan dengan level blok"},
    {"MORC-L005", "gunakan \\n \\t \\\\ \\\" \\{ \\}"},
    {"MORC-L006", "tambahkan }"},
    {"MORC-P001", "periksa sintaks di sekitar lokasi"},
    {"MORC-P002", "tambahkan isi dengan indentasi +1"},
    {"MORC-P003", "hapus end atau samakan kolomnya dengan header"},
    {"MORC-P004", "letakkan tepat setelah blok if pada kolom sama"},
    {"MORC-S001", "deklarasikan atau perbaiki ejaan"},
    {"MORC-S002", "ganti nama"},
    {"MORC-S003", "pindahkan ke dalam make"},
    {"MORC-S004", "sesuaikan dengan deklarasi"},
    {"MORC-S005", "beri nilai di semua jalur"},
    {"MORC-S006", "pindahkan ke dalam loop"},
    {"MORC-S010", "hapus garis bawah atau jangan diakses dari luar modul"},
    {"MORC-S011", "pecah siklus import"},
    {"MORC-S012", "periksa path (relatif terhadap berkas pengimpor)"},
    {"MORC-S013", "pindahkan ke berkas utama"},
    {"MORC-S014", "selesaikan blok sampai akhir agar transaksi di-commit"},
    {"MORC-S015", "gunakan widget: column, row, text, heading, button, input, checkbox, spacer, divider"},
    {"MORC-S009", "gunakan variabel biasa"},
    {"MORC-S007", "ubah state sumbernya"},
    {"MORC-S008", "pecah siklus"},
    {"MORC-T001", "ubah nilai atau anotasi tipe"},
    {"MORC-T002", "konversi eksplisit"},
    {"MORC-T003", "gunakan T?"},
    {"MORC-T004", "gunakan to_int/to_float/to_string"},
    {"MORC-T006", "tambahkan case Enum.Varian yang hilang atau case _"},
    {"MORC-M001", "jangan pakai variabel sumber"},
    {"MORC-M002", "persempit masa pinjaman"},
    {"MORC-M003", "biarkan pemilik membersihkan"},
    {"MORC-M005", "gunakan move atau borrow"},
    {"MORC-M004", "perpanjang pemilik atau persempit pinjaman"},
    {"MORC-X001", "tambahkan allow ... jika memang dimaksudkan"},
    {"MORC-X002", "bungkus dengan unsafe"},
    {"MORC-X003", "ganti profil atau hapus operasi"},
    {"MORC-X004", "gunakan parameter :nama"},
    {"MORC-X005", "hapus salah satu"},
    {"MORC-X006", "pilih profil lain"},
    {"MORC-D001", "periksa query"},
    {"MORC-D002", "deklarasikan variabel"},
    {"MORC-D003", "periksa skema"},
    {"MORC-D005", "persempit dengan WHERE/LIMIT"},
    {"MORC-D004", "periksa URI dan izin"},
    {"MORC-C001", "perbaiki argumen pemanggil"},
    {"MORC-C002", "perbaiki implementasi fungsi"},
    {"MORC-R001", "periksa panjang atau kunci"},
    {"MORC-R002", "periksa pembagi"},
    {"MORC-R003", "naikkan batas atau kurangi pemakaian"},
    {"MORC-R005", "lihat docs/ROADMAP.md"},
    {"MORC-R006", "periksa jalur dan izin"},
    {"MORC-R007", "pindahkan perubahan state ke badan button"},
    {"MORC-R004", "gunakan rentang lebih kecil"},
};

int diag_add_file(MorcDiagList *d, const char *name, const char *src, size_t len) {
    d->files = morc_xrealloc(d->files, (d->nfiles + 1) * sizeof *d->files);
    MorcSrcFile *f = &d->files[d->nfiles];
    f->name = morc_xstrdup(name ? name : "");
    f->src = src ? morc_xstrndup(src, len) : NULL;
    f->len = src ? len : 0;
    return (int)d->nfiles++;
}

void diag_init(MorcDiagList *d, const char *filename, const char *src, size_t srclen) {
    memset(d, 0, sizeof *d);
    diag_add_file(d, filename, src, srclen);
}

void diag_addv(MorcDiagList *d, const char *code, MorcSeverity sev, int line, int col, int len,
               const char *help, const char *fmt, va_list ap) {
    if (d->n == d->cap) {
        d->cap = d->cap ? d->cap * 2 : 8;
        d->v = morc_xrealloc_array(d->v, d->cap, sizeof *d->v);
    }
    MorcDiag *x = &d->v[d->n++];
    memset(x, 0, sizeof *x);
    strncpy(x->code, code, sizeof x->code - 1);
    x->sev = sev;
    x->line = line;
    x->col = col;
    x->len = len < 1 ? 1 : len;
    x->file = d->cur;

    va_list ap2;
    va_copy(ap2, ap);
    int n = vsnprintf(NULL, 0, fmt, ap2);
    va_end(ap2);
    x->msg = morc_xmalloc((size_t)n + 1);
    vsnprintf(x->msg, (size_t)n + 1, fmt, ap);

    if (!help) {
        for (size_t i = 0; i < sizeof HELP / sizeof HELP[0]; i++)
            if (strcmp(HELP[i].code, code) == 0) help = HELP[i].help;
    }
    x->help = help ? morc_xstrdup(help) : NULL;
}

void diag_add(MorcDiagList *d, const char *code, MorcSeverity sev, int line, int col, int len,
              const char *help, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    diag_addv(d, code, sev, line, col, len, help, fmt, ap);
    va_end(ap);
}

int diag_error_count(const MorcDiagList *d) {
    int c = 0;
    for (size_t i = 0; i < d->n; i++)
        if (d->v[i].sev == MORC_ERROR) c++;
    return c;
}

static int ndigits(int n) {
    int c = 1;
    while (n >= 10) { n /= 10; c++; }
    return c;
}

/* Ambil baris sumber ke-`line` (tanpa newline). */
static const char *line_at(const MorcSrcFile *f, int line, size_t *len) {
    if (!f || !f->src) return NULL;
    const char *p = f->src, *end = f->src + f->len;
    for (int l = 1; l < line && p < end; l++) {
        const char *nl = memchr(p, '\n', (size_t)(end - p));
        if (!nl) return NULL;
        p = nl + 1;
    }
    if (p > end) return NULL;
    const char *nl = memchr(p, '\n', (size_t)(end - p));
    size_t n = nl ? (size_t)(nl - p) : (size_t)(end - p);
    if (n > 0 && p[n - 1] == '\r') n--;
    *len = n;
    return p;
}

void diag_render(const MorcDiagList *d, FILE *out) {
    for (size_t i = 0; i < d->n; i++) {
        const MorcDiag *x = &d->v[i];
        const char *sev = x->sev == MORC_ERROR ? "error" : "warning";
        fprintf(out, "%s[%s]: %s\n", sev, x->code, x->msg);
        int w = ndigits(x->line);
        const MorcSrcFile *sf = (size_t)x->file < d->nfiles ? &d->files[x->file] : NULL;
        fprintf(out, "%*s--> %s:%d:%d\n", w, "", sf ? sf->name : "?", x->line, x->col);
        size_t ll = 0;
        const char *lt = line_at(sf, x->line, &ll);
        if (lt) {
            fprintf(out, "%*s |\n", w, "");
            fprintf(out, "%*d | ", w, x->line);
            int dcol = 0, caret_col = 0, caret_len = 0;
            for (size_t k = 0; k < ll; k++) {
                if ((int)k == x->col - 1) caret_col = dcol;
                if (lt[k] == '\t') { fputs("    ", out); dcol += 4; }
                else { fputc(lt[k], out); dcol++; }
            }
            if (x->col - 1 >= (int)ll) caret_col = dcol;
            fputc('\n', out);
            for (int k = 0; k < x->len && (size_t)(x->col - 1 + k) < ll; k++)
                caret_len += lt[x->col - 1 + k] == '\t' ? 4 : 1;
            if (caret_len < 1) caret_len = 1;
            fprintf(out, "%*s | %*s", w, "", caret_col, "");
            for (int k = 0; k < caret_len; k++) fputc('^', out);
            fputc('\n', out);
        }
        if (x->help) fprintf(out, "%*s = bantuan: %s\n", w, "", x->help);
        fputc('\n', out);
    }
}

void diag_clear(MorcDiagList *d) {
    for (size_t i = 0; i < d->n; i++) { free(d->v[i].msg); free(d->v[i].help); }
    d->n = 0;
}

void diag_free(MorcDiagList *d) {
    for (size_t i = 0; i < d->n; i++) {
        free(d->v[i].msg);
        free(d->v[i].help);
    }
    free(d->v);
    for (size_t i = 0; i < d->nfiles; i++) { free(d->files[i].name); free(d->files[i].src); }
    free(d->files);
    memset(d, 0, sizeof *d);
}
