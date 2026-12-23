# MORC

**MORC** adalah bahasa pemrograman bersintaks bersih (berbasis indentasi) dengan tipe statis bertahap, `enum` + pattern matching,
SQL bawaan, modul, dan executable mandiri. Compiler, VM, dan runtime ditulis dalam C11; satu binary tanpa runtime terpisah.

```morc
make sapa(nama)
    give "Halo, {nama}!"

show sapa("Dunia")
```

## Daftar isi

- [Pasang](#pasang) · [Mulai cepat](#mulai-cepat) · [Tur bahasa](#tur-bahasa) · [Perintah](#perintah)
- [Diagnostik](#diagnostik) · [Keamanan & batas](#keamanan--batas) · [Membangun & menguji](#membangun--menguji)
- [Struktur proyek](#struktur-proyek) · [Arah ke v1.0](#arah-ke-v10) · [Tanya jawab](#tanya-jawab)

## Pasang

**Linux, macOS, Android (Termux):**

```sh
curl -fsSL https://raw.githubusercontent.com/JANUARPROGRAM/Morc/main/install.sh | sh
```

**Windows (PowerShell):**

```powershell
irm https://raw.githubusercontent.com/JANUARPROGRAM/Morc/main/install.ps1 | iex
```

Atau unduh dari **[Releases](https://github.com/JANUARPROGRAM/Morc/releases/latest)** (tiap rilis menyertakan `SHA256SUMS`):

| Platform | Berkas |
|---|---|
| Linux x86-64 | `morc-linux-x86_64` |
| Linux ARM64 (Raspberry Pi, Termux/Android) | `morc-linux-aarch64` |
| macOS Apple Silicon | `morc-macos-arm64` |
| macOS Intel | `morc-macos-x86_64` |
| Windows x86-64 | `morc-windows-x86_64.exe` |

Panduan lengkap per OS dan pemecahan masalah: **[docs/INSTALL.md](docs/INSTALL.md)**.

## Mulai cepat

Simpan sebagai `halo.morc`:

```morc
nama = "Dunia"
show "Halo, {nama}!"
```

```sh
morc halo.morc          # jalankan
morc build halo.morc    # jadikan executable mandiri
```

## Tur bahasa

### Variabel, tipe, operator

```morc
umur = 18                  # Int
tinggi = 170.5             # Float
nama = "Ayu"               # String
aktif = true               # Bool
const PI = 3.14159         # tidak bisa diubah
skor: Int = 90             # anotasi opsional

show "{nama}, {umur} tahun, tinggi {tinggi}"
show aktif and not false
show skor + 1
show 7 / 2                 # 3.5  (selalu Float)
show 7 // 2                # 3    (bagi bulat)
show 7 % 2                 # 1
show PI * 2
```

### Alur program

```morc
nilai = 82

if nilai >= 90
    show "A"
otherwise if nilai >= 75
    show "B"
otherwise
    show "C"

repeat 3
    show "halo"

i = 0
while i < 3
    i = i + 1
show i

for n in range(1, 10)
    if n == 2
        skip               # lanjut ke putaran berikutnya
    if n == 5
        stop               # keluar dari loop
    show n
```

Blok ditandai indentasi 4 spasi; `end` boleh dipakai sebagai penutup eksplisit.

### Koleksi

```morc
angka = [10, 20, 30]
push(angka, 40)
show len(angka)
show angka[3]

orang = {nama: "Budi", umur: 20}     # record
orang.umur = 21
show orang

harga = {"apel": 5000, "jeruk": 7000} # map
harga["mangga"] = 9000
for buah in harga
    show "{buah}: {harga[buah]}"
```

Array, record, dan map bernilai (disalin saat di-assign), jadi tidak ada perubahan "diam-diam" lewat alias.

### Fungsi dan kontrak

```morc
make tambah(a: Int, b: Int) -> Int
    give a + b

make sapa(nama, salam)
    give "{salam}, {nama}!"

make bagi(a, b)
    require b != 0              # prasyarat
    ensure result * b == a      # pascasyarat
    give a / b

show tambah(2, 3)
show sapa(salam: "Halo", nama: "Dunia")   # argumen bernama
show bagi(10, 4)
```

### Struct

```morc
struct Titik
    x: Int
    y: Int

make jarak(p: Titik)
    give p.x + p.y

p = Titik(x: 3, y: 4)
show p
show jarak(p)
```

### Enum dan `match`

```morc
enum Hasil
    Ok(Int)
    Gagal(String)

make bagi(a: Int, b: Int) -> Hasil
    if b == 0
        give Hasil.Gagal("bagi nol")
    give Hasil.Ok(a // b)

for pembagi in [2, 0]
    match bagi(10, pembagi)
        case Hasil.Ok(v)
            show "hasil {v}"
        case Hasil.Gagal(pesan)
            show "error: {pesan}"
```

`match` pada enum wajib lengkap (atau punya `case _`); varian yang terlewat ditolak sebelum program jalan.

### Null safety

```morc
umur: Int? = null
show umur ?? 17           # nilai cadangan
umur = 20
if umur != null
    show umur + 1         # tipe otomatis menyempit menjadi Int
```

### Reaktif

```morc
state jumlah = 2
computed total = jumlah * 1500

show total
jumlah = 5
show total                # ikut berubah
```

### Kepemilikan resource

```morc
owned struct Berkas
    nama: String

a = Berkas(nama: "laporan")
b = move a               # 'a' tidak boleh dipakai lagi
show b.nama
```

### Modul

```morc
# berkas: lib/util.morc
make dua_kali(x)
    give x * 2
```

```morc
# berkas: utama.morc
import "lib/util.morc" as u
show u.dua_kali(21)
```

Nama yang diawali `_` privat; import melingkar ditolak.

### Database (SQLite bawaan)

```morc
database db = connect ":memory:"       # atau "data.db"

sql db:
    CREATE TABLE akun (nama TEXT PRIMARY KEY, saldo INTEGER);
    INSERT INTO akun VALUES ('ani', 100), ('budi', 50)

transaction db:                        # commit; bila ada error, rollback otomatis
    sql db:
        UPDATE akun SET saldo = saldo - 30 WHERE nama = 'ani'
    sql db:
        UPDATE akun SET saldo = saldo + 30 WHERE nama = 'budi'

batas = 60
kaya = sql db:
    SELECT nama, saldo FROM akun WHERE saldo >= :batas ORDER BY nama

for k in kaya
    show "{k.nama}: {k.saldo}"
```

Nilai selalu dikirim sebagai parameter terikat (`:batas`), tidak pernah digabung ke teks SQL.

### Izin keamanan

```morc
require security.strict     # tolak semua kecuali yang diizinkan
allow database

database db = connect ":memory:"
show db
```

## Perintah

| Perintah | Fungsi |
|---|---|
| `morc f.morc` | jalankan program |
| `morc --debug f.morc` | jalankan + jejak `call`, `var.assign`, `branch`, `loop`, `show` |
| `morc check f.morc` | periksa sintaks, nama, dan tipe tanpa menjalankan |
| `morc build f.morc [-o nama]` | executable mandiri (`.exe` di Windows) |
| `morc build -c f.morc` | bytecode `f.morcb` (jalankan: `morc f.morcb`) |
| `morc dis f.morc` | lihat bytecode |
| `morc ast f.morc` / `morc tokens f.morc` | lihat AST / token |
| `--max-steps N` | hentikan setelah N instruksi (cegah loop tak hingga) |
| `--interp` | jalankan dengan interpreter referensi |
| `--version`, `--help` | versi, bantuan |

## Diagnostik

Kesalahan diberi kode `MORC-xxxx`, lokasi, potongan baris, dan saran:

```text
error[MORC-S001]: nama 'umurr' tidak terdefinisi
 --> salah.morc:2:6
  |
2 | show umurr
  |      ^
  = bantuan: deklarasikan atau perbaiki ejaan

1 kesalahan; pemeriksaan gagal
```

Daftar lengkap: [docs/ERROR_CODES.md](docs/ERROR_CODES.md).

## Keamanan & batas

- Izin `allow`/`deny` dan profil `require security.*` diperiksa sebelum program berjalan.
- Batas bawaan untuk ukuran sumber/bytecode/import, hasil query, dan `range()`; dapat diubah lewat variabel lingkungan.
- Jalankan `.morcb` atau executable hanya dari sumber tepercaya. Detail: [SECURITY.md](SECURITY.md) dan [docs/HARDENING.md](docs/HARDENING.md).

## Membangun & menguji

Butuh compiler C11 (gcc atau clang). Termux: `pkg install clang`.

```sh
sh build.sh test                    # build -> build/morc, lalu seluruh spec test
sh tests/run_hardening.sh build/morc  # uji batas resource dan ketahanan
```

Build pertama mengompilasi SQLite bawaan (sekali saja). Tanpa database: `MORC_NO_SQLITE=1 sh build.sh`.
CMake: `cmake -S . -B build && cmake --build build && ctest --test-dir build`.
CI juga menjalankan ASan + UBSan, uji operan bytecode ekstrem, dan libFuzzer; lihat [docs/RELEASING.md](docs/RELEASING.md).

## Struktur proyek

```text
src/          lexer, parser, sema (tipe), vm (compiler, bytecode, VM), interp, runtime (SQLite), diag
include/      header
tests/        spec/ (program + keluaran), unit/, fuzz/, run_*.sh
examples/     contoh program
docs/         spesifikasi, panduan, roadmap
third_party/  SQLite (domain publik)
```

## Arah ke v1.0

MORC mengambil kekuatan andalan C, C++, Rust, JavaScript, Python, Go, Java, Kotlin, dan SQL: **backend native**, **ownership statis**,
**`trait`/generik/`Result`**, **closure & konkurensi**, **UI**, **pustaka standar & tooling**. Status tiap fitur:
[docs/V1_SCOPE.md](docs/V1_SCOPE.md) · tahapan: [docs/ROADMAP.md](docs/ROADMAP.md) · riwayat: [CHANGELOG.md](CHANGELOG.md).

## Tanya jawab

**Apakah executable hasil `morc build` berisi kode mesin?** Saat ini berisi bytecode yang ditempel ke binary `morc`; kompilasi native ada di roadmap (M4).

**Apakah `morc build` butuh compiler C?** Tidak. Cukup binary `morc`.

**Di Termux muncul `invalid system call`?** Build dari sumber: `pkg install clang git`, lalu `sh build.sh` (lihat [INSTALL.md](docs/INSTALL.md)).

**Bagaimana melaporkan bug?** Buat issue berisi program `.morc` kecil yang memunculkan masalah, keluaran, dan `morc --version`.

## Kontribusi

Fitur dianggap selesai bila ada spesifikasi, implementasi, test di `tests/spec/`, dokumentasi, dan batasan yang jelas.
Sebelum mengirim perubahan: `sh build.sh test` dan `sh tests/run_hardening.sh build/morc`.

[Indeks dokumentasi](docs/README.md) 
- [Tujuan Proyek (OBJECTIVE.md)](OBJECTIVE.md)
- [Lisensi MIT (LICENSE)](LICENSE)
