# Kode diagnostik MORC INSIGHT (v0.7)

Format: `MORC-<kategori><nnn>`. Severity default: `error`, kecuali tertulis lain.

| Kategori | Tahap |
|---|---|
| L | Lexer |
| P | Parser |
| S | Semantic analyzer |
| T | Type checker |
| M | Memory analyzer |
| X | Security (SENTINEL) |
| D | Data / SQL |
| C | Kontrak |
| R | Runtime |

| Kode | Arti | Saran standar |
|---|---|---|
| MORC-L001 | tab dipakai dalam indentasi | gunakan 4 spasi |
| MORC-L002 | string tidak ditutup | tambahkan `"` penutup |
| MORC-L003 | karakter tidak dikenal | hapus atau escape karakter |
| MORC-L004 | indentasi tidak konsisten (bukan kelipatan 4, naik >1 level, atau dedent ke level tak cocok) | samakan dengan level blok |
| MORC-L005 | escape string tidak valid | gunakan `\n \t \\ \" \{ \}` |
| MORC-L006 | interpolasi `{` tidak ditutup | tambahkan `}` |
| MORC-P001 | token tidak terduga | periksa sintaks di sekitar lokasi |
| MORC-P002 | blok kosong / indentasi isi blok hilang | tambahkan isi dengan indentasi +1 |
| MORC-P003 | `end` tidak menutup pernyataan majemuk | hapus `end` atau samakan kolomnya dengan header |
| MORC-P004 | `otherwise` tanpa `if` | letakkan tepat setelah blok `if` pada kolom sama |
| MORC-S001 | nama tidak terdefinisi | deklarasikan atau perbaiki ejaan |
| MORC-S002 | nama sudah didefinisikan sebagai hal lain (mis. fungsi) | ganti nama |
| MORC-S003 | `give` di luar fungsi | pindahkan ke dalam `make` |
| MORC-S004 | jumlah argumen tidak sesuai | sesuaikan dengan deklarasi |
| MORC-S005 | variabel mungkin belum diinisialisasi | beri nilai di semua jalur |
| MORC-S006 | `stop`/`skip` di luar loop | pindahkan ke dalam loop |
| MORC-S010 | akses nama privat (diawali `_`) milik modul lain | hapus garis bawah atau jangan diakses dari luar modul |
| MORC-S011 | import melingkar | pecah siklus import |
| MORC-S012 | modul tidak dapat dimuat (tidak ditemukan, alias ganda, path bukan string literal, terlalu dalam) | periksa path (relatif terhadap berkas pengimpor) |
| MORC-S013 | direktif keamanan di modul yang diimpor | pindahkan ke berkas utama |
| MORC-S014 | `give`/`stop`/`skip` keluar dari blok `transaction` | selesaikan blok sampai akhir agar transaksi di-commit |
| MORC-S015 | widget/properti UI tidak dikenal atau salah tempat | gunakan widget: column, row, text, heading, button, input, checkbox, spacer, divider |
| MORC-S009 | assignment ke `const` | gunakan variabel biasa |
| MORC-S007 | assignment langsung ke `computed` | ubah `state` sumbernya |
| MORC-S008 | siklus dependensi `computed` | pecah siklus |
| MORC-T001 | tipe tidak cocok (assignment, argumen, return) | ubah nilai atau anotasi tipe |
| MORC-T002 | operator tidak didefinisikan untuk tipe operand | konversi eksplisit |
| MORC-T003 | `null` pada tipe non-Option | gunakan `T?` |
| MORC-T004 | konversi implisit tidak aman | gunakan `to_int`/`to_float`/`to_string` |
| MORC-T006 | `match` pada enum tidak menangani semua varian | tambahkan `case Enum.Varian` yang hilang atau `case _` |
| MORC-M001 | pemakaian setelah `move` | jangan pakai variabel sumber |
| MORC-M002 | konflik borrow (`borrow` vs `borrow mut`) | persempit masa pinjaman |
| MORC-M003 | pembersihan ganda resource owned | biarkan pemilik membersihkan |
| MORC-M005 | nilai `owned` disalin implisit | gunakan `move` atau `borrow` |
| MORC-M004 | pinjaman hidup lebih lama dari pemilik | perpanjang pemilik atau persempit pinjaman |
| MORC-X001 | izin tidak diberikan | tambahkan `allow ...` jika memang dimaksudkan |
| MORC-X002 | operasi `unsafe` di luar blok `unsafe` | bungkus dengan `unsafe` |
| MORC-X003 | operasi dilarang oleh profil keamanan | ganti profil atau hapus operasi |
| MORC-X004 | query SQL dibentuk dari penggabungan string | gunakan parameter `:nama` |
| MORC-X005 | `allow` dan `deny` bertentangan | hapus salah satu |
| MORC-X006 | isolasi `sandbox` belum tersedia di platform ini | pilih profil lain |
| MORC-D001 | kesalahan sintaks/eksekusi SQL | periksa query |
| MORC-D002 | parameter `:nama` tidak terikat | deklarasikan variabel |
| MORC-D003 | tabel/kolom tidak ada di skema (**belum dihasilkan**: validasi skema statis belum ada; galat SQLite saat jalan memakai D001) | periksa skema |
| MORC-D005 | hasil query melebihi batas baris/byte (`MORC_MAX_DB_ROWS`, `MORC_MAX_DB_BYTES`) | persempit dengan `WHERE`/`LIMIT` |
| MORC-D004 | koneksi database gagal | periksa URI dan izin |
| MORC-C001 | prasyarat (`require`) gagal (runtime) | perbaiki argumen pemanggil |
| MORC-C002 | pascasyarat (`ensure`) gagal (runtime) | perbaiki implementasi fungsi |
| MORC-R001 | indeks atau kunci di luar batas / tidak ditemukan | periksa panjang atau kunci |
| MORC-R002 | pembagian dengan nol | periksa pembagi |
| MORC-R003 | batas sumber daya terlampaui | naikkan batas atau kurangi pemakaian |
| MORC-R005 | fitur bahasa belum diimplementasikan pada runtime ini | lihat docs/ROADMAP.md |
| MORC-R006 | kesalahan I/O (mis. file tidak bisa dibaca) | periksa jalur dan izin |
| MORC-R007 | tampilan UI mengubah state (hanya handler `button` yang boleh mengubah state) | pindahkan perubahan state ke badan `button` |
| MORC-R004 | overflow `Int` | gunakan rentang lebih kecil |

Lokasi untuk kode runtime (`C`, `R`) adalah baris pernyataan yang gagal (untuk `C001`: baris `require` itu sendiri).
