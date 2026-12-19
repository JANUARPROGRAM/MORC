# Memasang MORC

Semua rilis ada di https://github.com/JANUARPROGRAM/Morc/releases . Tiap rilis memuat binary statis (tanpa dependensi) dan `SHA256SUMS`.

| Platform | Berkas rilis |
|---|---|
| Linux x86-64 | `morc-linux-x86_64` |
| Linux ARM64 / Android (Termux) | `morc-linux-aarch64` |
| macOS Apple Silicon | `morc-macos-arm64` |
| macOS Intel | `morc-macos-x86_64` |
| Windows x86-64 | `morc-windows-x86_64.exe` |

Cek arsitektur: `uname -m` (Linux/macOS/Termux) — `x86_64` → x86-64, `aarch64`/`arm64` → ARM64. Windows: `$env:PROCESSOR_ARCHITECTURE`.

## Linux

```sh
curl -fsSL https://raw.githubusercontent.com/JANUARPROGRAM/Morc/main/install.sh | sh
morc --version
```

Terpasang di `~/.local/bin/morc` (ubah dengan `MORC_INSTALL_DIR=/usr/local/bin`; versi tertentu dengan `MORC_VERSION=v0.7.0`).
Jika `morc` tidak ditemukan, tambahkan `export PATH="$HOME/.local/bin:$PATH"` ke `~/.profile`.

Manual:

```sh
curl -fLO https://github.com/JANUARPROGRAM/Morc/releases/latest/download/morc-linux-x86_64
curl -fLO https://github.com/JANUARPROGRAM/Morc/releases/latest/download/SHA256SUMS
sha256sum -c SHA256SUMS --ignore-missing
chmod +x morc-linux-x86_64 && sudo mv morc-linux-x86_64 /usr/local/bin/morc
```

## macOS

```sh
curl -fsSL https://raw.githubusercontent.com/JANUARPROGRAM/Morc/main/install.sh | sh
```

Skrip memilih `morc-macos-arm64` (Apple Silicon) atau `morc-macos-x86_64` (Intel) otomatis. Jika mengunduh lewat browser, macOS dapat
memblokir binary yang tidak dikenal; lepaskan karantina dengan:

```sh
xattr -d com.apple.quarantine ./morc-macos-arm64 && chmod +x ./morc-macos-arm64
```

(atau: Pengaturan Sistem → Privasi & Keamanan → "Tetap Buka"). Verifikasi: `shasum -a 256 morc-macos-arm64`.

## Windows

PowerShell:

```powershell
irm https://raw.githubusercontent.com/JANUARPROGRAM/Morc/main/install.ps1 | iex
morc --version     # buka terminal baru agar PATH berlaku
```

Terpasang di `%LOCALAPPDATA%\Programs\Morc\morc.exe` dan ditambahkan ke PATH pengguna (tanpa hak administrator).
Manual: unduh `morc-windows-x86_64.exe`, ganti nama menjadi `morc.exe`, letakkan di folder yang ada di PATH.
Verifikasi: `Get-FileHash .\morc-windows-x86_64.exe -Algorithm SHA256`. Jika Windows SmartScreen menampilkan peringatan
untuk aplikasi tidak dikenal: "Informasi lebih lanjut" → "Tetap jalankan".

## Android (Termux)

```sh
curl -fsSL https://raw.githubusercontent.com/JANUARPROGRAM/Morc/main/install.sh | sh
```

Skrip memasang `morc-linux-aarch64` ke `$PREFIX/bin`. Jika `morc --version` gagal dengan pesan **`invalid system call`**
(filter keamanan Android pada versi/ROM tertentu), build dari sumber — memakai libc Android sendiri, jalur yang pasti cocok:

```sh
pkg install clang git
git clone https://github.com/JANUARPROGRAM/Morc && cd Morc
./build.sh test            # build pertama mengompilasi SQLite: beberapa menit di HP
cp build/morc $PREFIX/bin/morc
```

## Membangun dari sumber (semua OS)

- **Linux / macOS / Termux:** `./build.sh test` (butuh `cc`, `gcc`, atau `clang`). Variabel: `CC`, `BUILD_DIR`, `MORC_CFLAGS`, `MORC_LDFLAGS`, `MORC_NO_SQLITE=1`.
- **Windows:** gunakan binary rilis. Untuk membangun sendiri, pasang [MSYS2](https://www.msys2.org), buka shell *UCRT64*, lalu
  `pacman -S --needed mingw-w64-ucrt-x86_64-gcc make` dan `CC=gcc MORC_LDFLAGS=-static ./build.sh test`.
- **CMake (semua OS):** `cmake -S . -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build && ctest --test-dir build`.
- **Cross-compile Linux/Windows dengan zig:** `pip install ziglang`, lalu `scripts/build-zig.sh x86_64-windows-gnu dist/morc-windows-x86_64.exe`.

## Pemecahan masalah

| Gejala | Solusi |
|---|---|
| `morc: command not found` | folder pemasangan belum ada di `PATH` (lihat pesan di akhir pemasangan) |
| `Permission denied` | `chmod +x` pada berkas yang diunduh manual |
| `checksum TIDAK cocok` | unduhan rusak/dimanipulasi — pemasangan dibatalkan; coba ulang, jangan jalankan berkasnya |
| `invalid system call` di Termux | build dari sumber (bagian Android di atas) |
| macOS: "tidak dapat dibuka karena pengembangnya tidak dapat diverifikasi" | `xattr -d com.apple.quarantine <berkas>` |
| Build pertama lama | SQLite bawaan dikompilasi sekali; berikutnya cepat. Tanpa database: `MORC_NO_SQLITE=1` |

## Mencopot

Hapus berkas `morc` (`~/.local/bin/morc`, `$PREFIX/bin/morc`, atau `%LOCALAPPDATA%\Programs\Morc`). Tidak ada berkas konfigurasi lain.
