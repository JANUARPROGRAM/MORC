MORC

Modern Optimized Runtime Compiler

A modern general-purpose programming language built for performance, safety, and cross-platform development.

""License: MIT" (https://img.shields.io/badge/License-MIT-yellow.svg)" (LICENSE)
""Version" (https://img.shields.io/badge/version-0.7.0-blue.svg)" (https://github.com/JANUARPROGRAM/MORC/releases)
""GitHub Release" (https://img.shields.io/github/v/release/JANUARPROGRAM/MORC?include_prereleases)" (https://github.com/JANUARPROGRAM/MORC/releases)
""GitHub Stars" (https://img.shields.io/github/stars/JANUARPROGRAM/MORC)" (https://github.com/JANUARPROGRAM/MORC/stargazers)
""GitHub Issues" (https://img.shields.io/github/issues/JANUARPROGRAM/MORC)" (https://github.com/JANUARPROGRAM/MORC/issues)
""Platform" (https://img.shields.io/badge/platform-Android%20%7C%20Linux%20%7C%20Windows%20%7C%20macOS-blue)" (README.md)
""Built with" (https://img.shields.io/badge/built%20with-C11-informational)" (README.md)
**MORC** adalah bahasa pemrograman bersintaks bersih (berbasis indentasi) dengan tipe statis bertahap, `enum` + pattern matching,
SQL bawaan, modul, dan executable mandiri. Compiler, VM, dan pustaka runtime-nya ditulis dalam C11 tanpa dependensi eksternal.

```morc
make sapa(nama)
    give "Halo, {nama}!"

show sapa("Dunia")
```

```morc
enum Hasil
    Ok(Int)
    Gagal(String)

make bagi(a: Int, b: Int) -> Hasil
    if b == 0
        give Hasil.Gagal("bagi nol")
    give Hasil.Ok(a // b)

match bagi(7, 0)
    case Hasil.Ok(v)
        show "hasil {v}"
    case Hasil.Gagal(pesan)
        show "error: {pesan}"
```

```morc
database db = connect ":memory:"

sql db:
    CREATE TABLE tugas (judul TEXT, selesai INTEGER)

judul = "Belajar MORC"
sql db:
    INSERT INTO tugas VALUES (:judul, 0)

daftar = sql db:
    SELECT judul FROM tugas

for t in daftar
    show t.judul
```

## Pasang

| OS | Perintah |
|---|---|
| **Linux**, **macOS**, **Android (Termux)** | `curl -fsSL https://raw.githubusercontent.com/JANUARPROGRAM/Morc/main/install.sh \| sh` |
| **Windows** (PowerShell) | `irm https://raw.githubusercontent.com/JANUARPROGRAM/Morc/main/install.ps1 \| iex` |

Atau unduh langsung dari halaman **[Releases](https://github.com/JANUARPROGRAM/Morc/releases/latest)**:

| Platform | Berkas |
|---|---|
| Linux x86-64 | `morc-linux-x86_64` |
| Linux ARM64 (Raspberry Pi, Termux/Android) | `morc-linux-aarch64` |
| macOS Apple Silicon (M1/M2/M3/…) | `morc-macos-arm64` |
| macOS Intel | `morc-macos-x86_64` |
| Windows x86-64 | `morc-windows-x86_64.exe` |

Setiap rilis menyertakan `SHA256SUMS`. Langkah per OS, verifikasi checksum, build dari sumber, dan pemecahan masalah: **[docs/INSTALL.md](docs/INSTALL.md)**.

## Mulai cepat

```sh
morc --version
morc halo.morc                # jalankan
morc --debug halo.morc        # jalankan + jejak eksekusi (call, var.assign, branch, loop, show)
morc check halo.morc          # periksa sintaks, nama, dan tipe tanpa menjalankan
morc build halo.morc          # buat executable mandiri (halo, atau halo.exe di Windows)
morc build -c halo.morc       # buat bytecode halo.morcb  (jalankan: morc halo.morcb)
morc dis halo.morc            # lihat bytecode
```

Lebih banyak contoh ada di [`examples/`](examples/).

## Fitur

- **Sintaks berbasis indentasi**, interpolasi string `"nilai: {x + 1}"`, record/map/array/tuple, `struct`, fungsi dengan argumen bernama.
- **Tipe statis bertahap**: inferensi, anotasi opsional, `T?` + `??` (null safety), penyempitan tipe, kesalahan nama dan tipe dilaporkan sebelum program berjalan.
- **`enum` dengan data + `match`** bersarang (literal, `_`, pengikat) dengan pemeriksaan kelengkapan.
- **SQL bawaan (SQLite)**: `database`, blok `sql` dengan parameter terikat `:nama` (aman dari injeksi), hasil langsung bisa di-`for`, `transaction` dengan rollback otomatis.
- **Modul**: `import "lib/util.morc" as u`, nama privat `_x`, deteksi import melingkar.
- **Kontrak**: `require` / `ensure`; **reaktif**: `state` / `computed`.
- **Keamanan**: profil `require security.strict`, izin `allow` / `deny` (`database`, `filesystem.read`) yang diperiksa sebelum program berjalan.
- **Diagnostik jelas**: kode `MORC-xxxx`, potongan baris sumber, dan saran perbaikan — termasuk untuk error di dalam modul yang diimpor.
- **Satu binary**: VM bytecode, berkas `.morcb`, dan executable mandiri; tanpa runtime terpisah.

## Platform

Linux (x86-64, ARM64), macOS (Apple Silicon, Intel), dan Windows (x86-64). Setiap rilis dibangun dan diuji otomatis oleh
GitHub Actions di OS terkait; hasil ujinya tercantum di catatan rilis.

## Arah pengembangan

MORC menuju v1.0 dengan mengambil kekuatan andalan C, C++, Rust, JavaScript, Python, Go, Java, Kotlin, dan SQL:
**backend native** (IR terketik → C), **ownership statis**, **`trait`/generik/`Result`**, **closure & konkurensi**, **pustaka standar & tooling**
(`fmt`, `test`, `doc`, paket). Peta lengkap beserta status tiap fitur: **[docs/V1_SCOPE.md](docs/V1_SCOPE.md)** · tahapan: **[docs/ROADMAP.md](docs/ROADMAP.md)**.

## Membangun dari sumber

Butuh compiler C11 (gcc atau clang). Di Termux: `pkg install clang`.

```sh
./build.sh test            # build -> build/morc, lalu jalankan semua test
```

Build pertama mengompilasi SQLite bawaan (sekali saja). Tanpa database: `MORC_NO_SQLITE=1 ./build.sh`. Alternatif: CMake (`cmake -S . -B build && cmake --build build`).

## Dokumentasi

[Indeks dokumentasi](docs/README.md) · [Spesifikasi bahasa](docs/LANGUAGE_SPEC.md) · [Sintaks](docs/SYNTAX_SPEC.md) ·
[Kode error](docs/ERROR_CODES.md) · [Bytecode](docs/BYTECODE.md) · [Changelog](CHANGELOG.md) · [Keamanan](SECURITY.md) · .[OBJECTIVE](OBJECTIVE.md) · [MIT License](LICENSE)

SQLite disertakan di `third_party/sqlite` (domain publik) — lihat [docs/THIRD_PARTY.md](docs/THIRD_PARTY.md). 
