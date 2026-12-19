# MORC — Spesifikasi Bahasa (v0.7)

Status: spesifikasi yang **diimplementasikan di v0.7** dan sedang berkembang menuju 1.0 (lihat `V1_SCOPE.md`). Bagian yang dijalankan
VM ditandai di §9 dan `README.md`; sisanya adalah rancangan.
Kata **HARUS**, **TIDAK BOLEH**, dan **BOLEH** dipakai dalam arti normatif.

## 1. Identitas

| | |
|---|---|
| Nama | MORC (Modern Optimized Runtime Compiler) |
| Ekstensi | `.morc` |
| Jenis | bahasa pemrograman serbaguna, statically typed dengan type inference |
| Implementasi compiler | C11, CMake |
| Encoding sumber | UTF-8 tanpa BOM; akhir baris `\n` atau `\r\n` (dinormalisasi ke `\n`) |

Tujuan desain: mudah dipelajari pemula, fleksibel untuk ahli, aman secara default, diagnostik jelas,
dan tidak memiliki fitur palsu (setiap fitur punya spesifikasi, implementasi, test, dokumentasi, dan daftar keterbatasan).

## 2. Struktur leksikal

- **Komentar:** `#` sampai akhir baris.
- **Identifier:** `[A-Za-z_][A-Za-z0-9_]*` (ASCII pada M0). Huruf besar/kecil dibedakan.
- **Literal:** `Int` (`42`, `1_000`, `0xFF`), `Float` (`190.5`, `1e3`), `Bool` (`true`, `false`),
  `String` (`"..."`), `null`.
- **String:** UTF-8, satu baris. Escape: `\n \t \\ \" \{ \}`. Interpolasi `{ekspresi}` di dalam string.
  Escape lain adalah error `MORC-L005`. `{` yang tidak ditutup adalah `MORC-L006`.
- **Keyword terpesan:** lihat `SYNTAX_SPEC.md` §9.

## 3. Sistem tipe

| Tipe | Keterangan |
|---|---|
| `Int` | bilangan bulat bertanda 64-bit; overflow adalah error runtime `MORC-R004` (tidak wrap diam-diam) |
| `Float` | IEEE 754 binary64 |
| `Bool` | `true` / `false` |
| `String` | teks UTF-8, immutable |
| `Byte` | 0..255 |
| `Array<T>` | urutan homogen; literal `[1, 2, 3]` |
| `Map<K, V>` | pemetaan homogen; literal `{"a": 1}` |
| `Option<T>` | `T?`; nilai `null` hanya sah untuk `Option` |
| `Result<T, E>` | hasil sukses atau gagal |
| Tuple | `(Int, Int)`; literal `(800, 600)` |
| Record | tipe anonim dengan field bernama; literal `{name: "Januar", age: 18}` |
| `struct` / `enum` / `trait` / generic | dideklarasikan pada grammar M0; semantik lengkap pada M2 |

**Inferensi.** Variabel mengambil tipe dari ekspresi pertamanya. Anotasi eksplisit: `x: Int = 5`.
Parameter fungsi BOLEH tanpa anotasi (lihat isu terbuka I-1).

**Literal `{...}`.** Jika setiap key berupa identifier telanjang (`name:`), itu **record**. Jika key
berupa ekspresi lain (`"a": 1`), itu **Map**. Mencampur keduanya adalah `MORC-P001`.

**Konversi implisit.** Hanya yang aman dan tidak ambigu: `Int` → `Float` dalam ekspresi aritmetika campuran,
dan `T` → `Option<T>`. Selain itu `MORC-T004`/`MORC-T001`. Konversi eksplisit memakai fungsi `to_int`, `to_float`, `to_string`.

## 4. Ekspresi dan semantik

- Evaluasi kiri ke kanan; `and`/`or` short-circuit.
- `/` pada operand angka selalu menghasilkan `Float` (`100 / 5` → `20.0`); `//` pembagian bulat; `%` sisa.
  Pembagian dengan nol: `MORC-R002`.
- `==` / `!=` hanya antara tipe yang sama (atau `Int`/`Float`); selain itu `MORC-T002`.
- `a ?? b`: jika `a` adalah `null` hasilnya `b`.
- Indeks array di luar batas: `MORC-R001`.
- `show x` mencetak representasi teks `x` diikuti newline. `Float` dicetak dalam bentuk terpendek yang
  round-trip dan selalu memuat `.` atau `e` (`20.0`, `190.5`). `Bool` dicetak `true`/`false`.

## 5. Variabel dan lingkup

- Assignment `x = expr` pada nama yang belum ada **mendeklarasikan** variabel di lingkup blok saat ini.
- Assignment pada nama yang sudah ada di lingkup yang melingkupinya **mengubah** variabel itu (tidak ada
  shadowing implisit). Tipenya TIDAK BOLEH berubah (`MORC-T001`).
- `const x = expr` membuat variabel immutable.
- Deklarasi tanpa nilai `x: Int` HARUS diberi nilai di semua jalur sebelum dibaca (`MORC-S005`).

## 6. Fungsi dan kontrak

```morc
make divide(a, b)
    require b != 0
    ensure result * b == a
    give a / b
```

- `make nama(param[: Tipe], ...) [-> Tipe]` mendeklarasikan fungsi; `give` mengembalikan nilai.
- `give` di luar fungsi: `MORC-S003`. Fungsi tanpa `give` mengembalikan `Unit` (tak terlihat).
- `require` (di awal fungsi) = prasyarat; gagal → `MORC-C001`. `ensure` = pascasyarat, boleh memakai `result` (kontekstual, hanya di dalam `ensure`);
  gagal → `MORC-C002`. Kontrak dievaluasi saat runtime pada M3; analisis statis adalah target lanjutan.

## 7. Keputusan desain M0

| ID | Keputusan | Alasan |
|---|---|---|
| D-01 | `/` selalu `Float`, `//` untuk bilangan bulat | menghindari jebakan pembagian bulat bagi pemula |
| D-02 | Overflow `Int` adalah error, bukan wrap | aman secara default |
| D-03 | Tidak ada shadowing implisit | `count = count + 1` di dalam loop harus mengubah variabel luar |
| D-04 | Literal `{ident: v}` = record, `{expr: v}` = Map | contoh `06-collections` memakai record heterogen |
| D-05 | `null` hanya untuk `Option` | null safety |
| D-06 | Operator logika berupa kata: `and`, `or`, `not` | keterbacaan |
| D-07 | `require` di top level diikuti `security.` = direktif profil; di dalam fungsi = prasyarat | contoh `09-security` dan `07-contract` memakai kata yang sama; keyword `security` menghilangkan ambiguitas |

| D-08 | `otherwise if` adalah rantai, bukan blok bersarang | menghindari indentasi dalam; bentuk bersarang tetap sah |
| D-10 | `//` adalah pembagian floor (`-7 // 2` = `-4`), `%` mengikuti tanda pembagi (`-7 % 3` = `2`) | konsisten satu sama lain: `a == (a // b) * b + a % b` |
| D-11 | `String + String` adalah penyambungan; `String` tidak bisa dijumlah dengan tipe lain (`MORC-T002`) | jelas dan aman |
| D-12 | `Int` ke `Float` otomatis pada assignment/argumen bertipe `Float`; kebalikannya `MORC-T001` | satu-satunya konversi implisit yang aman |
| D-13 | `{}` kosong adalah Map kosong | record tanpa field tidak berguna |
| D-14 | Tipe variabel yang tidak dianotasi ditetapkan oleh nilai pertamanya dan tidak boleh berubah (`null` hanya mengosongkan variabel yang diinisialisasi dengan `null`/`T?`) | null safety dengan inferensi |
| D-15 | Tipe bertahap: parameter tanpa anotasi bertipe `Any`; tipe kembalian tanpa anotasi disimpulkan dari `give` | menyelesaikan isu I-1 secara sementara: ramah pemula, tetap aman karena pemeriksaan runtime tetap berjalan |
| D-16 | Elemen `Array` dan kunci/nilai `Map` harus bertipe sama (campuran `Int`/`Float` menjadi `Float`) | spesifikasi homogen ditegakkan statis (`MORC-T001`) |
| D-17 | Modul: nama tingkat atas modul yang diimpor diberi awalan `<nama-berkas>.` secara internal (mis. `shapes.Point`); awalan itu juga tampak di keluaran/diagnostik (`shapes.Point(x: 0, y: 0)`), bukan alias | sederhana dan tanpa tabrakan; alias hanya berlaku di berkas pengimpor |
| D-18 | Isi tingkat atas modul dijalankan sekali saat pertama diimpor, dependensi lebih dulu | perilaku yang dapat diprediksi |
| D-19 | Variabel tingkat atas modul lain boleh dibaca dan di-assign lewat `alias.nama`; ekspor dibatasi hanya oleh konvensi `_` (privat) | tanpa sintaks `export` dulu; dapat diperketat kemudian |
| D-20 | Varian enum selalu dikualifikasi (`Enum.Varian`) | tidak ada pencemaran nama global; mirip Rust `Enum::Varian` |
| D-21 | `match` pada enum wajib lengkap (atau ada penampung) | keamanan: varian baru tidak terlewat diam-diam |
| D-22 | Hasil `sql` yang menghasilkan kolom = `Array` berisi record; selain itu = `Int` (baris terdampak) | tanpa tipe `Rows` khusus; langsung bisa di-`for`, `len`, indeks |
| D-23 | Parameter SQL hanya `:nama` dari variabel; tidak ada interpolasi teks ke SQL | injeksi SQL mustahil by-construction |
| D-24 | `transaction` = BEGIN/COMMIT; galat membatalkan; dilarang keluar dengan `give/stop/skip` | transaksi tidak boleh menggantung |
| D-09 | `app` dan `result` kontekstual, bukan keyword terpesan | contoh `07-contract` memakai `result` dan `08-database` memakai `app` sebagai nama variabel; ditemukan saat parser M1 menolak contoh itu |

## 8. Isu terbuka (harus diputuskan sebelum M2)

- **I-1** *(diputuskan sementara, D-15)* Parameter tanpa tipe bertipe `Any` (gradual typing). Perlu ditinjau ulang bila
  ingin generic sungguhan/monomorfisasi.
- **I-2** Penanganan error: `Result` sebagai tipe sudah ada, tetapi sintaks propagasi (`try` / `?`) belum ditetapkan.
  Pada M0, error I/O dan SQL menghentikan program dengan diagnostik.
- **I-3** *(sebagian diputuskan, D-17..D-19)* `import` antar-berkas ada; belum ada `export` eksplisit, impor selektif, re-export, atau `morpkg`.
- **I-4** Strategi manajemen memori managed (RC + deteksi siklus vs tracing GC) — lihat `MEMORY_SECURITY_SPEC.md`.
- **I-5** Concurrency (`async`, `thread`) — kata kunci dicadangkan, semantik belum ditetapkan.

## 9. Status implementasi

Tersedia: front-end (lexer, parser, AST, diagnostik berkode), analisis semantik/tipe statis (tipe bertahap, Option, enum + `match`
lengkap, izin), bytecode compiler + VM + verifier + `.morcb`, executable mandiri, modul (`import`), SQLite (`database`/`sql`/`transaction`),
`state`/`computed`, kontrak, `--debug`, dan interpreter pohon-AST sebagai implementasi referensi.
Ownership (`move`/`borrow`), batas indeks, pembagian nol, overflow, dan kontrak diperiksa **saat baris dieksekusi**; analisis ownership statis
(M5), `trait`/`impl`/generik (M2), UI (M8), dan backend native (M4) adalah tahap berikutnya. Rincian per fitur ada di `README.md` dan `V1_SCOPE.md`.
