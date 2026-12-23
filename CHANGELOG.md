# Changelog

Format: tiap versi merangkum fitur yang ditambahkan. Versi `0.x` = menuju 1.0 (lihat `docs/V1_SCOPE.md`).

## 0.7.1 — pengerasan keamanan (lihat docs/HARDENING.md)
- **Perbaikan verifier bytecode**: operan `-1` pada lompatan/konstanta lolos validasi (baca di luar batas) dan pemeriksaan slot dapat overflow.
- Batas resource: ukuran sumber/bytecode/total import, baris & byte hasil query (`MORC-D005`), `range()`, `--max-steps`.
- Modul yang merupakan symlink ke berkas non-`.morc` ditolak; overflow bertanda pada `range()` diperbaiki.
- CI: ASan+UBSan, operan ekstrem, libFuzzer, ARM64 native, tanpa `continue-on-error`.

## 0.7.0
- **Database SQLite**: `database x = connect "..."`, blok `sql` dengan parameter terikat `:nama`, hasil `SELECT` = array record,
  `transaction` (commit / rollback), izin `database`, SQLite 3.52 disertakan.
- **Dukungan lintas-OS**: Linux (x86-64, ARM64), macOS (arm64, x86-64), Windows (x86-64); executable mandiri di tiap OS.
- Workflow GitHub Actions: build + uji + rilis otomatis; `install.sh` / `install.ps1`.

## 0.6.0
- `enum` dengan data, `match` mendalam (pola bersarang, literal, `_`), pemeriksaan kelengkapan (`MORC-T006`), enum antar-modul.
- Dokumen `V1_SCOPE.md`: peta fitur menuju 1.0.

## 0.5.0
- Modul: `import "berkas.morc" as alias`, nama privat `_x`, import melingkar terdeteksi, diagnostik per-berkas.

## 0.4.x
- Bytecode compiler + VM + verifier, berkas `.morcb`, executable mandiri, `morc --debug`, CLI `morc berkas.morc`.
- Binary statis (musl) untuk Linux x86-64 dan ARM64.

## 0.3.0
- Analisis semantik/tipe statis (tipe bertahap, Option, definite assignment, izin).

## 0.2.0
- Interpreter pohon-AST, kontrak, `state`/`computed`, struct, `match` literal.

## 0.1.0
- Lexer (indentasi, string interpolasi, blok SQL mentah), parser, AST, diagnostik `MORC-xxxx`.

## 0.0.0
- Fondasi bahasa: spesifikasi, grammar, kode error, spec tests.
