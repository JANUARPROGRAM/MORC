# MORC — Roadmap

Target v1.0 dan peta fitur per bahasa: lihat **`V1_SCOPE.md`**. Perubahan urutan/lingkup dicatat di sini.
Satu fitur dianggap selesai bila punya spesifikasi, implementasi, test, dokumentasi, dan daftar keterbatasan.

| Tahap | Isi | Status |
|---|---|---|
| **M0** Fondasi bahasa | spesifikasi, grammar formal, kode error, spec tests | ✅ selesai |
| **M1** Front-end | lexer (indentasi, blok SQL), parser, AST, diagnostik `MORC-xxxx` | ✅ selesai |
| **M2** Semantik & tipe | nama, tipe bertahap, Option/null safety, enum + `match` lengkap, izin statis | ✅ inti selesai · ⏳ `trait`/`impl`, generik, `Result`/`?`, exception, integer ukuran tetap |
| **M3** Eksekusi | bytecode compiler + VM + verifier + `.morcb`, executable mandiri, `--debug`, modul `import` | ✅ inti selesai · ⏳ closure/lambda, `defer`, comprehension, optimasi, GC opsional |
| **M4** Backend native | IR terketik → kode C → `cc`/`clang`, FFI C | ⏳ direncanakan |
| **M5** Memori | analisis ownership statis (`move`/`borrow`), `drop` deterministik, `unsafe` terbatas | ⏳ direncanakan (pemeriksaan runtime sudah ada) |
| **M6** Data & keamanan | SQLite (`database`/`sql`/`transaction`), izin SENTINEL | ✅ inti selesai · ⏳ validasi skema statis, `morc audit`, sandbox OS |
| **M7** TRACE | rekam, replay deterministik, step, reverse | ⏳ `--debug` dasar sudah ada |
| **M8** Konkurensi & UI | goroutine/channel, `async`/`await`, UI deklaratif, hot reload | ⏳ `state`/`computed` sudah ada |
| **M9** Ekosistem | pustaka standar, `morc fmt/test/doc/lint`, `morpkg`, REPL, WebAssembly | ⏳ direncanakan |
| **M10** Stabilisasi | spec freeze, aturan kompatibilitas, benchmark terpublikasi, rilis 1.0 | ⏳ kriteria di `V1_SCOPE.md` |

✅ tersedia dan teruji · ⏳ sedang/akan dikerjakan.

**Distribusi:** setiap rilis menyediakan binary Linux (x86-64, ARM64), macOS (Apple Silicon, Intel), dan Windows (x86-64),
dibangun dan diuji otomatis oleh GitHub Actions (`.github/workflows/build.yml`). Lihat `INSTALL.md` dan `RELEASING.md`.

**Catatan arsitektur:** interpreter pohon-AST (`--interp`) dipertahankan sebagai implementasi referensi untuk membandingkan VM.
"Executable mandiri" saat ini = bytecode yang ditempel ke binary `morc` (lihat `BYTECODE.md`); kode native datang di M4.
