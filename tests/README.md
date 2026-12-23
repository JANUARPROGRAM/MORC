# Spec tests

Setiap test ada di `tests/spec/`: program `NAME.morc` plus **salah satu** dari

- `NAME.out` — stdout yang diharapkan (program harus selesai dengan exit code 0), atau
- `NAME.err` — satu baris `KODE line N` (mis. `MORC-L001 line 2`); program harus ditolak (atau berhenti saat runtime untuk kategori
  `C`/`R`/`M`/`D001`) dengan diagnostik pertama tersebut dan exit code ≠ 0.

Modul pendukung test `import` ada di `tests/spec/modules/`.

## Menjalankan

```sh
tests/run_spec.sh build/morc            # Linux/macOS/Termux (atau: ./build.sh test)
tests/run_spec.sh dist/morc-windows-x86_64.exe   # Windows, dari Git Bash
MORC_RUNNER=qemu-aarch64-static tests/run_spec.sh ./wrapper-qemu.sh   # binary ARM64 di mesin x86-64
```

- Kategori `L`, `P`, `S`, `T`, `X` dan `D002` diuji **statis** dengan `morc check` (program ditolak sebelum berjalan).
- Kategori `M`, `C`, `R`, `D001` dan semua keluaran `.out` dijalankan dalam **4 cara yang harus sama hasilnya**: VM, interpreter (`--interp`),
  bytecode `.morcb`, dan executable mandiri. `MORC_RUNNER` mengawali pemanggilan executable mandiri (untuk emulator/Rosetta).
- Diagnostik `M`/`C`/`R` muncul saat baris itu dieksekusi sampai analisis ownership statis (M5) tersedia.
- Test database memakai `:memory:` kecuali `t98` yang membuat `morc_spec_t98.db` di folder kerja (dihapus otomatis).

CI (`.github/workflows/build.yml`) menjalankan suite ini untuk setiap binary di OS-nya.

## Uji ketahanan
```sh
sh tests/run_hardening.sh build/morc        # batas resource, import, database, VM
sh tests/run_unit.sh build/morc             # operan bytecode ekstrem (pakai build ASan/UBSan untuk hasil bermakna)
sh tests/run_fuzz.sh build/morc 60          # libFuzzer (butuh clang + libclang-rt)
```
