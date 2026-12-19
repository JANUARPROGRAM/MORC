# MORC bytecode (v0.7)

Mesin tumpukan (stack machine). Dihasilkan oleh `morc build -c`, dijalankan oleh `morc x.morcb` atau tertanam
di executable mandiri. Lihat isinya dengan `morc dis`.

## Instruksi

Setiap instruksi: `op a b c d` (+ `line col file` sumber untuk diagnostik; program multi-berkas digabung jadi satu modul bytecode). Ringkasan:

| Kelompok | Op |
|---|---|
| Nilai | `CONST NULL TRUE FALSE POP TAKE` (`TAKE` = salin semantik-nilai; `a=1` bila sumbernya variabel/anggota/indeks, memicu `M005` untuk nilai owned) |
| Variabel | `LOAD MOVE DECL DECLU STORE BIND` (`b=1` = global; `DECL/STORE` membawa indeks tipe `c`) |
| Operator | `BIN NEG NOT EQRAW CONCAT CHKBOOL` |
| Alur | `JMP JF JF_KEEP JT_KEEP JNN REPEAT_INIT REPEAT_NEXT FOR_INIT FOR_NEXT` |
| Panggilan | `CALL CONSTRUCT CALLB FSREAD RET CHKRET CONTRACT` |
| Koleksi | `ARRAY TUPLE RECORD MAP INDEX MEMBER SETINDEX SETMEMBER` |
| Enum | `ENUMNEW ISVARIANT PAYLOAD` (konstruksi varian, uji varian, ambil payload) |
| Database | `DBOPEN SQL DBTX` (buka koneksi; jalankan SQL dengan parameter terikat; BEGIN/COMMIT) |
| Lain | `SHOW FAIL HALT NOP` (`FAIL` = galat yang sudah diketahui saat kompilasi, mis. fitur `R005`) |

Variabel level atas menjadi **global**; variabel di fungsi dan blok bersarang menjadi **slot lokal** pada frame.
`computed` dikompilasi menjadi fungsi tanpa parameter yang dipanggil setiap kali dibaca.

## Format berkas `.morcb`

`"MORCBC05"` lalu, semuanya little-endian: tabel berkas sumber (nama + teks, berkas 0 = utama; tiap instruksi membawa indeks berkasnya), konstanta, tipe (sebagai teks, mis. `Array<Int>?`),
struct, enum (varian + tipe payload), fungsi (kode + nama slot), tabel permutasi argumen bernama, nama global, profil keamanan, daftar `allow`/`deny`.
Tipe disimpan sebagai teks dan diurai ulang saat dimuat.

## Verifikasi saat dimuat (dan setelah kompilasi)

Indeks konstanta/tipe/fungsi/slot di dalam batas; lompatan di dalam kode; operan valid; `RET` hanya di fungsi, `HALT` hanya
di `<main>`; **kedalaman tumpukan konsisten di setiap titik temu** dan tidak pernah negatif. Hasil compiler selalu
diverifikasi sebelum dijalankan (kegagalan = bug compiler, dilaporkan sebagai kesalahan internal).

**Batasan keamanan:** verifier belum memeriksa *tipe* nilai di tumpukan. Bytecode dari sumber tak tepercaya **tidak aman**
dijalankan. Fuzzing 2.400 berkas hasil mutasi acak (3 putaran) di bawah AddressSanitizer menemukan 3 crash di putaran pertama; semuanya
diperbaiki dan 1.760 berkas berikutnya tidak menemukan crash. Itu bukan bukti keamanan.

## Executable mandiri

`morc build x.morc` menyalin binary `morc` itu sendiri lalu menempelkan bytecode + trailer `[panjang][MORCEXE1]` di ujungnya.
Saat dijalankan, binary memeriksa dirinya sendiri dan menjalankan program tertanam. Lokasi binary yang berjalan dicari per OS:
`/proc/self/exe` (Linux/Android), `_NSGetExecutablePath` (macOS), `GetModuleFileName` (Windows; hasil build otomatis berakhiran `.exe`).
Ini **bukan** kompilasi ke kode mesin: ukuran ≈ ukuran `morc` + bytecode. Backend native direncanakan di M4.
