Menerbitkan rilis

Rilis MORC dibuat otomatis oleh ".github/workflows/build.yml" ketika tag dengan pola "v*" didorong ke GitHub.

Persiapan

Sebelum membuat rilis:

1. Perbarui versi di "src/main.c" ("MORC_VERSION") dan "CMakeLists.txt" jika diperlukan.
2. Perbarui "CHANGELOG.md".
3. Jalankan pengujian lokal.
4. Commit dan push perubahan ke branch "main".

Membuat tag rilis

git tag v0.7.1
git push origin v0.7.1

Alur CI/CD

Workflow menjalankan pekerjaan berikut:

1. build-linux-windows: membangun binary Linux x86-64, Linux ARM64, dan Windows x86-64 menggunakan Zig.
2. build-macos: membangun binary macOS ARM64 dan x86-64 menggunakan Apple Clang.
3. test-linux: menjalankan "--version", suite spesifikasi, dan hardening pada runner Linux x86-64 dan ARM64 native.
4. test-windows: menjalankan "--version", suite spesifikasi, dan hardening pada Windows.
5. Pengujian macOS: ARM64 menjalankan suite spesifikasi dan hardening. x86-64 menjalankan suite spesifikasi melalui Rosetta.
6. sanitize: menjalankan suite spesifikasi, hardening, dan unit test dengan AddressSanitizer (ASan) serta UndefinedBehaviorSanitizer (UBSan).
7. fuzz: menjalankan libFuzzer selama 60 detik pada pemuat dan eksekusi bytecode.
8. release: mengumpulkan binary, membuat "SHA256SUMS", dan menerbitkan GitHub Release.

Gerbang rilis

Job "release" membutuhkan keberhasilan job:

- "build-linux-windows"
- "build-macos"
- "test-linux"
- "test-windows"
- "sanitize"
- "fuzz"

Jika salah satu job yang dibutuhkan gagal, job release tidak dijalankan.

Perlu diperhatikan bahwa pengujian macOS x86-64 saat ini hanya menjalankan suite spesifikasi, bukan hardening.

Menjalankan workflow secara manual

Buka tab Actions → build → Run workflow pada repository GitHub.

Workflow manual menjalankan proses build dan pengujian. Penerbitan release tetap hanya dijalankan ketika workflow dipicu oleh tag yang sesuai.

Izin GitHub Actions

Workflow menggunakan "GITHUB_TOKEN" bawaan GitHub Actions. Izin "contents: write" hanya diberikan kepada job "release"; job lainnya menggunakan izin baca.

Verifikasi unduhan

Setelah release diterbitkan, verifikasi binary menggunakan checksum:

sha256sum -c SHA256SUMS

Catatan: checksum harus diverifikasi terhadap file yang sesuai dengan daftar "SHA256SUMS".