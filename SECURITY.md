# Keamanan

## Melaporkan kerentanan
Buka **Security → Report a vulnerability** di repositori GitHub ini (laporan privat), atau buat issue tanpa detail eksploit.

## Panduan penggunaan
- Jalankan berkas **`.morcb` dan executable hasil `morc build` hanya dari sumber yang tepercaya**. Verifier memeriksa struktur bytecode
  (indeks, lompatan, kedalaman tumpukan) tetapi belum memeriksa tipe nilai; bytecode yang dirancang jahat tidak dijamin aman.
- Teks sumber program ikut tertanam di `.morcb` dan executable mandiri; jangan menanam rahasia (kata sandi, token) di kode sumber.
- `morc --debug` mencetak nilai variabel apa adanya; jangan dipakai pada data rahasia.
- Database: nilai selalu dikirim sebagai parameter terikat; tidak ada cara bawaan menggabungkan nilai ke teks SQL.
  Berkas `.db` SQLite tidak dienkripsi.
- Profil `sandbox` belum tersedia (ditolak dengan `MORC-X006`); izin `allow`/`deny` adalah pemeriksaan bahasa, bukan isolasi proses oleh OS.
- Verifikasi unduhan dengan `SHA256SUMS` (otomatis oleh `install.sh` / `install.ps1`).

## Batas resource
Batas ukuran sumber/bytecode/import, hasil query, dan `range()` ada secara bawaan; lihat `docs/HARDENING.md`.
Untuk menjalankan program tak tepercaya, gunakan `--max-steps` dan isolasi OS (container/VM) — MORC belum punya sandbox sendiri.
