# MORC — Spesifikasi Sintaks (v0.7)

Grammar formal ada di `grammar/morc.ebnf`. Dokumen ini menjelaskan aturan yang tidak bisa dinyatakan EBNF murni.

## 1. Baris dan blok

1. Tidak ada titik koma. Satu pernyataan = satu baris logis.
2. **Indentasi membentuk blok.** Satu level = **tepat 4 spasi**.
3. **Tab TIDAK BOLEH** dipakai untuk indentasi → `MORC-L001`.
4. Indentasi baris HARUS salah satu dari: sama dengan level saat ini, tepat +1 level (hanya setelah header blok),
   atau kembali ke level yang pernah terbuka. Selain itu → `MORC-L004` (termasuk bukan kelipatan 4, naik >1 level,
   atau turun ke level yang tidak cocok).
5. Baris kosong dan baris yang hanya berisi komentar tidak memengaruhi indentasi.
6. Di dalam `( )`, `[ ]`, `{ }` baris baru diabaikan (literal multi-baris, argumen panjang).
7. Header blok adalah baris yang diakhiri konstruk blok (`if`, `otherwise`, `repeat`, `while`, `for`, `make`,
   `match`/`case`, `struct`, `enum`, `trait`, `impl`, `unsafe`, `window`, widget, dst.). Isinya HARUS berada pada
   baris berikutnya dengan indentasi +1. Blok kosong → `MORC-P002`. Blok satu baris di baris yang sama tidak ada pada M0.
8. Lexer menghasilkan token `NEWLINE`, `INDENT`, `DEDENT`; parser tidak melihat spasi.

### Penutup eksplisit `end`

`end` bersifat opsional dan menutup **seluruh pernyataan majemuk** (bukan satu cabang). `end` HARUS berada
di kolom yang sama dengan header pernyataan itu:

```morc
if age >= 18
    show "Adult"
otherwise
    show "Underage"
end
```

`end` yang tidak menutup pernyataan majemuk apa pun → `MORC-P003`. Menumpuk `end` pada blok bersarang diperbolehkan
selama setiap `end` menutup pernyataan yang kolomnya cocok.

### `if` / `otherwise`

`otherwise` HARUS langsung mengikuti blok `if`/`otherwise if` pada kolom yang sama; selain itu `MORC-P004`.
Rantai `otherwise if` setara dengan `otherwise` yang berisi `if` bersarang.

## 2. Pernyataan

| Bentuk | Contoh |
|---|---|
| Output | `show "Hello"` |
| Assignment / deklarasi | `age = 18`, `x: Int = 5`, `const pi = 3.14` |
| Kondisi | `if a` / `otherwise if b` / `otherwise` |
| Ulang tetap | `repeat 5` |
| Ulang kondisi | `while count <= 10` |
| Iterasi | `for user in users` |
| Kontrol loop | `stop` (break), `skip` (continue); di luar loop → `MORC-S006` |
| Fungsi | `make greet(name)` ... `give "Hello, {name}!"` |
| Kontrak | `require b != 0`, `ensure result > 0` |
| Cocokkan | `match value` dengan cabang `case pola` |
| Unsafe | `unsafe` + blok |
| Pemanggilan | `calculate(15)` |

## 3. Ekspresi dan prioritas operator (tinggi → rendah)

1. Postfix: `a.b`, `a[i]`, `a(x)`
2. Unary: `-x`, `move x`, `borrow x`, `borrow mut x`
3. `*  /  //  %`
4. `+  -`
5. `<  <=  >  >=  ==  !=` (tidak asosiatif: `a < b < c` → `MORC-P001`)
6. `not`
7. `and`
8. `or`
9. `??`

## 4. String dan interpolasi

`"Nama: {name}"` mengevaluasi ekspresi di dalam `{}` dan mengonversinya ke teks. Ekspresi apa pun boleh,
kecuali yang berisi string literal bersarang pada M0. Literal kurung kurawal: `\{` dan `\}`.

## 5. Blok SQL

```morc
users = sql app:
    SELECT id, name, age
    FROM users
    WHERE age >= :minimum_age
```

Setelah `sql NAMA:` lexer masuk **mode mentah**: seluruh baris ber-indentasi lebih dalam sampai DEDENT diambil
apa adanya sebagai teks SQL (tidak ada interpolasi `{}`). Parameter `:nama` diikat dari variabel di lingkup;
nilai TIDAK PERNAH digabung ke teks query. Detail di `DEBUG_DATA_UI_SPEC.md`.

Transaksi: `transaction NAMA:` + blok (kata `transaction` bersifat kontekstual, boleh tetap dipakai sebagai nama variabel).

## 6. Direktif keamanan

Di awal berkas (sebelum deklarasi lain):

```morc
require security.server
allow network
deny filesystem.root
```

`require security.<profil>` memilih profil; `allow`/`deny` menyatakan izin. Lihat `MEMORY_SECURITY_SPEC.md`.

## 7. Reaktif

`state nama = ekspresi` dan `computed nama = ekspresi`. Penugasan ke `state` memicu evaluasi ulang
`computed` yang bergantung padanya. Assignment langsung ke `computed` adalah `MORC-S007`.

## 8. UI

`app "Judul"`, `window nama:` berisi properti (`title = ...`) dan widget (`column:`, `row:`, `text "..."`,
`button "label":`), lalu `run nama`. Nama widget bersifat kontekstual (bukan keyword terpesan).

## 8a. Enum dan pola

```morc
enum Shape
    Circle(Float)
    Rect(Float, Float)
    Empty

s = Shape.Circle(2.0)            # konstruksi: Enum.Varian(args); varian tanpa data: Shape.Empty
match s
    case Shape.Circle(r)         # pola varian: Enum.Varian(sub-pola...)
        show 3.0 * r * r
    case Shape.Rect(w, _)        # `_` = abaikan; nama = ikat variabel; literal = harus sama (mis. Ok(0))
        show w
    case Shape.Empty
        show 0
```

- Varian **harus dikualifikasi** dengan nama enum (`Shape.Circle`), juga di pola; dari modul lain: `alias.Shape.Circle`.
- Pola bisa bersarang (`Expr.Add(Expr.Num(n), _)`), memakai literal, `_`, atau nama pengikat.
- `match` pada enum **harus lengkap**: setiap varian ditangani, atau ada `case _` / `case nama` sebagai penampung → jika tidak `MORC-T006`.
  Arm dengan sub-pola yang bisa gagal (literal/varian bersarang) tidak dianggap menutup variannya.
- Enum bersifat nilai: `==` membandingkan varian dan payload secara struktural; payload diperiksa tipenya saat konstruksi (`MORC-T001`).

## 8b. Import

```morc
import "lib/util.morc"          # alias bawaan = nama berkas tanpa .morc  ->  util.fungsi(...)
import "lib/util" as u          # alias eksplisit; ekstensi .morc boleh dihilangkan
```

- `import` harus berada di **awal berkas** (boleh bercampur dengan direktif keamanan); di tempat lain → `MORC-P001`.
- Path berupa string literal, relatif terhadap **berkas yang mengimpor** (atau absolut).
- Modul dimuat **sekali** walau diimpor banyak kali (diamond); dependensi dijalankan lebih dulu, lalu isi tingkat atas modul
  (pernyataan, deklarasi `state`, dst.), lalu berkas pengimpor. Program akhir adalah satu gabungan.
- Akses lewat `alias.nama`: fungsi (`u.f(1)`), struct (`u.P(x: 1)`), variabel/`state` tingkat atas (`u.counter`), dan tipe (`p: u.P`).
- Nama yang diawali `_` bersifat **privat**: `u._x` → `MORC-S010`.
- Import melingkar → `MORC-S011`; modul tidak ditemukan/alias ganda → `MORC-S012`; direktif keamanan di modul → `MORC-S013`
  (profil keamanan hanya ditentukan berkas utama).
- Variabel lokal atau global bernama sama dengan alias menang atas alias (`u.x` menjadi akses anggota biasa).

## 9. Keyword terpesan

`show make give if otherwise repeat while for in stop skip end require ensure state computed const struct enum trait impl
match case true false null and or not database connect sql window run allow deny security unsafe move borrow mut owned import`

**Kontekstual (bukan keyword terpesan):** `app` (deklarasi hanya bila di level atas dan diikuti string, `app "Judul"`;
selain itu nama biasa, mis. `database app = connect ...`) dan `result` (merujuk nilai kembalian hanya di dalam `ensure`;
selain itu nama biasa, mis. `result = divide(100, 5)`). Nama widget dan properti UI (`column`, `text`, `title`, ...) juga kontekstual.

Dicadangkan untuk masa depan: `export async await thread try`.

## 10. Contoh blok salah dan diagnostiknya

| Kode | Masalah |
|---|---|
| `MORC-L001` | tab dalam indentasi |
| `MORC-L004` | dedent ke level yang tidak cocok / bukan kelipatan 4 |
| `MORC-P002` | header blok tanpa isi |
| `MORC-P003` | `end` tanpa pernyataan majemuk |
| `MORC-P004` | `otherwise` tanpa `if` |
