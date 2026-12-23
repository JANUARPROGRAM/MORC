# Pengerasan v0.7.1 — tanggapan audit

| # | Temuan audit | Verifikasi | Perbaikan | Regresi |
|---|---|---|---|---|
| 1 | Overflow bertanda pada pemeriksaan slot bytecode | **Terkonfirmasi**; ditemukan juga celah lebih serius: operan `-1` bentrok dengan penanda "tidak ada", lolos validasi → baca luar batas | penanda eksplisit; batas dengan pengurangan | `tests/unit/verify_extremes.c` (terbukti menangkap bug lama: heap-buffer-overflow) |
| 2 | Pembaca sumber tanpa batas | Terkonfirmasi | batas 64 MiB, pemeriksaan overflow, galat rapi | `tests/run_hardening.sh` |
| 3 | Import tanpa batas ukuran | Terkonfirmasi | batas per-berkas & total; symlink ke non-`.morc` ditolak | `tests/run_hardening.sh` |
| 4 | Hasil query tanpa batas | Terkonfirmasi | 100.000 baris / 64 MiB (`MORC-D005`), `SQLITE_LIMIT_LENGTH` | `t103`–`t105`, hardening |
| 5 | QEMU gagal dipasang di CI | Sesuai laporan | uji ARM64 **native** (`ubuntu-24.04-arm`), runner dipin | job `test-linux` |
| 6 | `continue-on-error` | Terkonfirmasi | dihapus; rilis menunggu semua job | job `release` |
| 7–8 | ASan/UBSan belum di CI | Terkonfirmasi | job `sanitize` (UB fatal, deteksi leak) | suite penuh + hardening |
| 9 | Fuzzing bytecode belum ada di repo | Terkonfirmasi | libFuzzer: pemuat & eksekusi (`--max-steps`, tanpa efek samping) | job `fuzz`, `tests/run_fuzz.sh` |
| 10–12 | Stress/regression test | Terkonfirmasi | hardening: import dalam/banyak/siklus/tak terbaca, database rusak/besar/kosong, VM | `tests/run_hardening.sh` |

Temuan tambahan yang diperbaiki: overflow bertanda pada `range(-1, INT64_MAX)`.

Pertumbuhan buffer kritis memakai `morc_grow_cap` / `morc_xrealloc_array` (cek overflow). Kegagalan alokasi menghentikan program dengan pesan.

## Batas bawaan (ubah lewat variabel lingkungan)

| Variabel | Bawaan |
|---|---|
| `MORC_MAX_SOURCE` | 64 MiB per berkas sumber |
| `MORC_MAX_IMPORT_TOTAL` | 256 MiB |
| `MORC_MAX_BYTECODE` | 256 MiB |
| `MORC_MAX_DB_ROWS` | 100.000 |
| `MORC_MAX_DB_BYTES` | 64 MiB |
| `MORC_MAX_RANGE` | 1.000.000 elemen |

Belum dibatasi otomatis: waktu CPU (pakai `--max-steps`, hanya VM) dan total memori program.
