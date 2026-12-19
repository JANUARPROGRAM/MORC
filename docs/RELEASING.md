# Menerbitkan rilis

Rilis dibuat otomatis oleh `.github/workflows/build.yml` ketika sebuah **tag `vX.Y.Z`** didorong:

```sh
# 1. naikkan versi di src/main.c (MORC_VERSION) dan CMakeLists.txt, perbarui CHANGELOG.md, commit & push ke main
# 2. buat tag dan dorong
git tag v0.7.0
git push origin v0.7.0
```

Alur kerja:

1. `build-linux-windows` (Ubuntu + zig): membangun `morc-linux-x86_64`, `morc-linux-aarch64`, `morc-windows-x86_64.exe` (statis).
2. `build-macos` (macOS): membangun `morc-macos-arm64` dan `morc-macos-x86_64` dengan Apple clang.
3. `test-linux` / `test-windows` / (uji di job macOS): menjalankan `tests/run_spec.sh` dengan binary tadi **di OS masing-masing**
   (ARM64 Linux lewat qemu, macOS Intel lewat Rosetta).
4. `release`: mengumpulkan semua binary, membuat `SHA256SUMS`, menulis catatan rilis (berisi status uji tiap OS), dan membuat GitHub Release.

Pada push biasa dan pull request, workflow yang sama membangun dan menguji tanpa menerbitkan rilis.
Tidak diperlukan secret tambahan: workflow memakai `GITHUB_TOKEN` bawaan (izin `contents: write` hanya untuk job rilis).
Jalankan manual dari tab **Actions → build → Run workflow**.

Catatan: uji macOS dan Windows tidak menggagalkan rilis (`continue-on-error`); hasilnya dicatat di catatan rilis supaya jujur
bila ada OS yang belum lulus. Setelah beberapa rilis stabil, hapus `continue-on-error` agar menjadi gerbang wajib.
