#define _POSIX_C_SOURCE 200809L
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <fcntl.h>
#include <io.h>
#include <windows.h>
#endif
#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif
#include "morc/ast.h"
#include "morc/bytecode.h"
#include "morc/diag.h"
#include "morc/imports.h"
#include "morc/interp.h"
#include "morc/limits.h"
#include "morc/lexer.h"
#include "morc/parser.h"
#include "morc/sema.h"
#include "morc/util.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#define MORC_VERSION "0.7.1"
#define EXE_MAGIC "MORCEXE1"
#define EXE_TRAILER 16

typedef struct {
    int debug, interp, bytecode_only;
    unsigned long long max_steps;
    const char *out_path;
} Opts;

/* ---------- berkas ---------- */

/* Membaca berkas dengan batas ukuran. `envname` = variabel lingkungan yang dapat mengubah batas (untuk pesan). */
static unsigned char *read_all(const char *path, size_t *len, size_t max, const char *envname, int quiet) {
    int err = 0;
    unsigned char *b = morc_read_file_limited(path, max, len, &err);
    if (b || quiet) return b;
    switch (err) {
    case 1: fprintf(stderr, "morc: tidak dapat membuka '%s'\n", path); break;
    case 2: fprintf(stderr, "morc: '%s' melebihi batas ukuran %zu byte (ubah dengan %s)\n", path, max, envname); break;
    case 3: fprintf(stderr, "morc: kehabisan memori saat membaca '%s'\n", path); break;
    default: fprintf(stderr, "morc: galat saat membaca '%s'\n", path); break;
    }
    return NULL;
}

static int has_suffix(const char *s, const char *suf) {
    size_t a = strlen(s), b = strlen(suf);
    return a >= b && strcmp(s + a - b, suf) == 0;
}

/* ---------- executable mandiri (bytecode ditempel di ujung binary morc) ---------- */

/* Lokasi berkas executable yang sedang berjalan (untuk membaca program tertanam / menyalin diri saat build). */
static int own_path(char *path, size_t n) {
#if defined(_WIN32)
    DWORD r = GetModuleFileNameA(NULL, path, (DWORD)n);
    return r > 0 && r < n;
#elif defined(__APPLE__)
    uint32_t sz = (uint32_t)n;
    return _NSGetExecutablePath(path, &sz) == 0;
#else
    snprintf(path, n, "/proc/self/exe");
    return 1;
#endif
}

static int own_path_read(unsigned char **buf, size_t *len) {
    char path[4096];
    if (!own_path(path, sizeof path)) return 0;
    *buf = read_all(path, len, morc_env_limit("MORC_MAX_BYTECODE", MORC_DEFAULT_MAX_BYTECODE) + ((size_t)16u << 20), "MORC_MAX_BYTECODE", 1);
    return *buf != NULL;
}

/* Bila binary ini membawa program tertanam, kembalikan payload (salinan) dan ukuran bagian binary aslinya. */
static unsigned char *embedded_payload(size_t *plen, size_t *exe_len) {
    unsigned char *exe;
    size_t n;
    if (!own_path_read(&exe, &n)) return NULL;
    if (n < EXE_TRAILER || memcmp(exe + n - 8, EXE_MAGIC, 8) != 0) { free(exe); return NULL; }
    uint64_t pl = 0;
    for (int i = 0; i < 8; i++) pl |= (uint64_t)exe[n - 16 + (size_t)i] << (8 * i);
    if (pl > n - EXE_TRAILER) { free(exe); return NULL; }
    unsigned char *p = morc_xmalloc((size_t)pl + 1);
    memcpy(p, exe + n - EXE_TRAILER - (size_t)pl, (size_t)pl);
    *plen = (size_t)pl;
    if (exe_len) *exe_len = n - EXE_TRAILER - (size_t)pl;
    free(exe);
    return p;
}

static int build_exe(const Module *m, const char *out_path) {
    unsigned char *exe;
    size_t n;
    if (!own_path_read(&exe, &n)) {
        fprintf(stderr, "morc: tidak dapat menemukan berkas executable morc ini. Pakai -c untuk membuat .morcb.\n");
        return 2;
    }
    if (n >= EXE_TRAILER && memcmp(exe + n - 8, EXE_MAGIC, 8) == 0) { /* kita sendiri sebuah bundle: buang payload lama */
        uint64_t pl = 0;
        for (int i = 0; i < 8; i++) pl |= (uint64_t)exe[n - 16 + (size_t)i] << (8 * i);
        if (pl <= n - EXE_TRAILER) n -= EXE_TRAILER + (size_t)pl;
    }
    unsigned char *pbuf = NULL;
    size_t plen = 0;
    module_write_mem(m, &pbuf, &plen);
    FILE *o = fopen(out_path, "wb");
    if (!o) { fprintf(stderr, "morc: tidak dapat menulis '%s'\n", out_path); free(exe); free(pbuf); return 2; }
    fwrite(exe, 1, n, o);
    fwrite(pbuf, 1, plen, o);
    unsigned char tr[EXE_TRAILER];
    for (int i = 0; i < 8; i++) tr[i] = (unsigned char)(((uint64_t)plen >> (8 * i)) & 0xFF);
    memcpy(tr + 8, EXE_MAGIC, 8);
    fwrite(tr, 1, EXE_TRAILER, o);
    fclose(o);
#ifndef _WIN32
    chmod(out_path, 0755);
#endif
    free(exe);
    free(pbuf);
    return 0;
}

/* ---------- eksekusi modul ---------- */

static int run_module(const Module *m, const Opts *o) {
    MorcDiagList dl;
    diag_init(&dl, m->nfiles ? m->file_names[0] : "<bytecode>", m->nfiles ? m->file_texts[0] : NULL, m->nfiles ? m->file_lens[0] : 0);
    for (size_t i = 1; i < m->nfiles; i++) diag_add_file(&dl, m->file_names[i], m->file_texts[i], m->file_lens[i]);
    VmOptions vo = {o->debug ? stderr : NULL, o->max_steps};
    int rc = vm_run_ex(m, &dl, stdout, &vo);
    if (diag_error_count(&dl)) {
        fflush(stdout);
        diag_render(&dl, stderr);
        fprintf(stderr, "%d kesalahan; eksekusi dihentikan\n", diag_error_count(&dl));
    }
    diag_free(&dl);
    return rc ? 1 : 0;
}

static int run_embedded(const unsigned char *payload, size_t plen, const Opts *o) {
    char err[200];
    Module *m = module_read(payload, plen, err, sizeof err);
    if (!m) { fprintf(stderr, "morc: program tertanam rusak: %s\n", err); return 2; }
    int rc = run_module(m, o);
    module_free(m);
    return rc;
}

/* ---------- front-end ---------- */

typedef struct {
    unsigned char *raw;
    const char *body;
    size_t blen;
    MorcDiagList dl;
    TokenVec tv;
    MorcArena ar;
    Node *prog;
} Front;

static void front_free(Front *f) {
    diag_free(&f->dl);
    tokens_free(&f->tv);
    arena_free(&f->ar);
    free(f->raw);
}

static void print_tokens(const TokenVec *tv) {
    for (size_t i = 0; i < tv->n; i++) {
        const Token *t = &tv->v[i];
        printf("%d:%d\t%s", t->line, t->col, tok_kind_name(t->kind));
        if (t->kind == T_STRING) {
            for (int j = 0; j < t->nparts; j++) printf(" %s<%s>", t->parts[j].is_expr ? "{expr}" : "lit", t->parts[j].text);
        } else if (t->kind == T_SQLTEXT) {
            printf(" <%s>", t->text);
        } else if (t->text && (t->kind == T_IDENT || t->kind == T_INT || t->kind == T_FLOAT)) {
            printf(" %s", t->text);
        }
        putchar('\n');
    }
}

/* mode: 0 = penuh (lex+parse+sema), 1 = tanpa sema (ast), 2 = hanya lex (tokens) */
static int frontend(const char *path, Front *f, int mode) {
    memset(f, 0, sizeof *f);
    size_t len = 0;
    f->raw = read_all(path, &len, morc_env_limit("MORC_MAX_SOURCE", MORC_DEFAULT_MAX_SOURCE), "MORC_MAX_SOURCE", 0);
    if (!f->raw) return 2;
    f->body = (const char *)f->raw;
    f->blen = len;
    if (len >= 3 && f->raw[0] == 0xEF && f->raw[1] == 0xBB && f->raw[2] == 0xBF) { f->body += 3; f->blen -= 3; }
    diag_init(&f->dl, path, f->body, f->blen);
    lex_source(f->body, f->blen, &f->dl, &f->tv);
    if (mode == 2) return diag_error_count(&f->dl) ? 1 : 0;
    if (diag_error_count(&f->dl) == 0) {
        f->prog = parse_program(&f->tv, &f->dl, &f->ar);
        if (f->prog) f->prog = resolve_imports(f->prog, path, &f->dl, &f->ar);
        if (f->prog && mode == 0) sema_check(f->prog, &f->dl);
    }
    return diag_error_count(&f->dl) ? 1 : 0;
}

static void report(Front *f, const char *what) {
    fflush(stdout);
    diag_render(&f->dl, stderr);
    fprintf(stderr, "%d kesalahan; %s\n", diag_error_count(&f->dl), what);
}

/* ---------- CLI ---------- */

static void usage(FILE *o) {
    fputs("MORC " MORC_VERSION " — bahasa pemrograman MORC\n"
          "\n"
          "Pemakaian:\n"
          "  morc <berkas.morc>              jalankan program\n"
          "  morc --debug <berkas.morc>      jalankan + cetak jejak eksekusi (stderr)\n"
          "  morc build <berkas.morc> [-o x] buat executable mandiri (default: nama berkas tanpa .morc; di Windows + .exe)\n"
          "  morc build -c <berkas.morc>     buat bytecode saja (.morcb); jalankan dengan: morc x.morcb\n"
          "  morc check <berkas.morc>        periksa sintaks + nama + tipe tanpa menjalankan\n"
          "  morc dis <berkas>               tampilkan bytecode (dari .morc atau .morcb)\n"
          "  morc ast|tokens <berkas.morc>   tampilkan AST / token (pengembangan)\n"
          "\n"
          "Opsi:\n"
          "  -d, --debug     jejak eksekusi: call, var.assign, branch, loop, show\n"
          "      --interp    pakai interpreter pohon-AST (referensi) alih-alih VM\n"
          "      --max-steps N  hentikan program setelah N instruksi VM (cegah loop tak hingga)\n"
          "  -o <berkas>     nama keluaran untuk build\n"
          "  -c, --bytecode  build menghasilkan .morcb, bukan executable\n"
          "  -v, --version   versi        -h, --help   bantuan\n"
          "\n"
          "Belum tersedia: test, fmt, lint, audit, doc, debugger interaktif/replay.\n",
          o);
}

static int is_command(const char *s) {
    static const char *C[] = {"run", "check", "build", "dis", "ast", "tokens"};
    for (size_t i = 0; i < sizeof C / sizeof C[0]; i++) if (!strcmp(s, C[i])) return 1;
    return 0;
}

static int load_module_from(const char *path, const Opts *o, Module **out, int *rc_out) {
    Front f;
    int rc = frontend(path, &f, 0);
    if (rc) {
        if (rc == 1) report(&f, "pemeriksaan gagal");
        front_free(&f);
        *rc_out = rc;
        return 0;
    }
    (void)o;
    *out = compile_program(f.prog, &f.dl);
    front_free(&f);
    char verr[200];
    if (module_verify(*out, verr, sizeof verr) != 0) {
        fprintf(stderr, "morc: kesalahan internal compiler (bytecode tidak lolos verifikasi): %s\n", verr);
        module_free(*out);
        *out = NULL;
        *rc_out = 3;
        return 0;
    }
    return 1;
}

int main(int argc, char **argv) {
    Opts o;
    memset(&o, 0, sizeof o);
#ifdef _WIN32
    _setmode(_fileno(stdout), _O_BINARY); /* keluaran identik di semua OS: akhir baris "\n" */
    _setmode(_fileno(stderr), _O_BINARY);
#endif

    /* executable mandiri: ada program tertanam di binary ini */
    {
        size_t plen;
        unsigned char *pl = embedded_payload(&plen, NULL);
        if (pl) {
            for (int i = 1; i < argc; i++) if (!strcmp(argv[i], "--debug") || !strcmp(argv[i], "-d")) o.debug = 1;
            int rc = run_embedded(pl, plen, &o);
            free(pl);
            return rc;
        }
    }

    const char *cmd = NULL, *file = NULL, *flag_cmd = NULL;
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        if (!strcmp(a, "-v") || !strcmp(a, "--version")) { puts("morc " MORC_VERSION); return 0; }
        if (!strcmp(a, "-h") || !strcmp(a, "--help")) { usage(stdout); return 0; }
        if (!strcmp(a, "-d") || !strcmp(a, "--debug")) o.debug = 1;
        else if (!strcmp(a, "--interp")) o.interp = 1;
        else if (!strcmp(a, "--max-steps")) {
            if (i + 1 >= argc) { fprintf(stderr, "morc: --max-steps butuh angka\n"); return 2; }
            char *end;
            o.max_steps = strtoull(argv[++i], &end, 10);
            if (*end || o.max_steps == 0) { fprintf(stderr, "morc: --max-steps butuh bilangan bulat > 0\n"); return 2; }
        }
        else if (!strcmp(a, "-c") || !strcmp(a, "--bytecode")) o.bytecode_only = 1;
        else if (!strcmp(a, "-o")) {
            if (i + 1 >= argc) { fprintf(stderr, "morc: -o butuh nama berkas\n"); return 2; }
            o.out_path = argv[++i];
        } else if (!strcmp(a, "--check") || !strcmp(a, "--ast") || !strcmp(a, "--tokens") || !strcmp(a, "--dis") ||
                   !strcmp(a, "--build") || !strcmp(a, "--run")) flag_cmd = a + 2;
        else if (a[0] == '-' && a[1] != '\0') { fprintf(stderr, "morc: opsi tidak dikenal '%s' (lihat morc --help)\n", a); return 2; }
        else if (!cmd && !file && is_command(a)) cmd = a;
        else if (!file) file = a;
        else { fprintf(stderr, "morc: argumen berlebih '%s'\n", a); return 2; }
    }
    if (!cmd) cmd = flag_cmd ? flag_cmd : "run";
    if (!file) {
        usage(stderr);
        return 2;
    }
    int is_bc = has_suffix(file, ".morcb");

    /* .morcb: hanya run / dis */
    if (is_bc || ((!strcmp(cmd, "run") || !strcmp(cmd, "dis")) && !has_suffix(file, ".morc") && 0)) {
        size_t len;
        unsigned char *buf = read_all(file, &len, morc_env_limit("MORC_MAX_BYTECODE", MORC_DEFAULT_MAX_BYTECODE), "MORC_MAX_BYTECODE", 0);
        if (!buf) return 2;
        char err[200];
        Module *m = module_read(buf, len, err, sizeof err);
        free(buf);
        if (!m) { fprintf(stderr, "morc: %s: %s\n", file, err); return 2; }
        int rc;
        if (!strcmp(cmd, "dis")) { module_disasm(m, stdout); rc = 0; }
        else if (!strcmp(cmd, "run")) rc = run_module(m, &o);
        else { fprintf(stderr, "morc: perintah '%s' butuh berkas sumber .morc\n", cmd); rc = 2; }
        module_free(m);
        return rc;
    }

    if (!strcmp(cmd, "tokens")) {
        Front f;
        int rc = frontend(file, &f, 2);
        if (rc != 2) print_tokens(&f.tv);
        if (rc == 1) report(&f, "pemeriksaan gagal");
        if (rc != 2) front_free(&f);
        return rc;
    }
    if (!strcmp(cmd, "ast")) {
        Front f;
        int rc = frontend(file, &f, 1);
        if (rc == 0) ast_dump(f.prog, stdout);
        else if (rc == 1) report(&f, "pemeriksaan gagal");
        if (rc != 2) front_free(&f);
        return rc;
    }
    if (!strcmp(cmd, "check")) {
        Front f;
        int rc = frontend(file, &f, 0);
        if (rc == 0) printf("%s: OK (sintaks, nama, dan tipe lolos pemeriksaan statis; pemeriksaan owned/borrow/runtime tidak termasuk)\n", file);
        else if (rc == 1) report(&f, "pemeriksaan gagal");
        if (rc != 2) front_free(&f);
        return rc;
    }

    if (!strcmp(cmd, "run") && o.interp) {
        Front f;
        int rc = frontend(file, &f, 0);
        if (rc == 0) {
            if (o.debug) fprintf(stderr, "morc: --debug hanya tersedia untuk VM (abaikan --interp)\n");
            rc = interp_run(f.prog, &f.dl, stdout) != 0 ? 1 : 0;
            if (rc) report(&f, "eksekusi dihentikan");
        } else if (rc == 1) report(&f, "pemeriksaan gagal");
        if (rc != 2) front_free(&f);
        return rc;
    }

    /* run / build / dis: perlu modul bytecode */
    Module *m = NULL;
    int rc = 0;
    if (!load_module_from(file, &o, &m, &rc)) return rc;
    if (!strcmp(cmd, "dis")) {
        module_disasm(m, stdout);
    } else if (!strcmp(cmd, "build")) {
        char outbuf[1024];
        const char *out = o.out_path;
        if (!out) {
            snprintf(outbuf, sizeof outbuf, "%s", file);
            if (o.bytecode_only) {
                char *dot = strrchr(outbuf, '.');
                char *slash = strrchr(outbuf, '/');
                if (dot && (!slash || dot > slash)) *dot = '\0';
                strncat(outbuf, ".morcb", sizeof outbuf - strlen(outbuf) - 1);
            } else if (has_suffix(outbuf, ".morc")) {
                outbuf[strlen(outbuf) - 5] = '\0';
            } else {
                strncat(outbuf, ".out", sizeof outbuf - strlen(outbuf) - 1);
            }
#ifdef _WIN32
            if (!o.bytecode_only && !has_suffix(outbuf, ".exe")) strncat(outbuf, ".exe", sizeof outbuf - strlen(outbuf) - 1);
#endif
            out = outbuf;
        }
        if (o.bytecode_only) {
            FILE *f = fopen(out, "wb");
            if (!f) { fprintf(stderr, "morc: tidak dapat menulis '%s'\n", out); rc = 2; }
            else { module_write(m, f); fclose(f); printf("bytecode: %s\n", out); }
        } else {
            rc = build_exe(m, out);
            if (rc == 0) printf("executable: %s\n", out);
        }
    } else {
        rc = run_module(m, &o);
    }
    module_free(m);
    return rc;
}
