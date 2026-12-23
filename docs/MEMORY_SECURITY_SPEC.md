# MORC — Model Memori dan MORC SENTINEL (v0.7)

Status: **sebagian diimplementasikan (pemeriksaan runtime, izin statis/dinamis; lihat §6).** MORC TIDAK mengklaim memory safety penuh sampai analyzer
dan runtime-nya ada dan lulus test. Dokumen ini menetapkan *apa yang harus dijamin*, bukan *apa yang sudah dijamin*.

## 1. Tiga kategori nilai

| Kategori | Tipe | Perilaku |
|---|---|---|
| **Value** | `Int`, `Float`, `Bool`, `Byte`, tuple/record yang seluruh field-nya value | disalin; tidak ada heap |
| **Managed** | `String`, `Array`, `Map`, `struct`, `enum` biasa | semantik nilai bagi pengguna (copy-on-write); runtime yang mengelola |
| **Owned** | `owned struct`, `owned enum` (mis. handle file/socket/koneksi) | tepat satu pemilik; dibersihkan deterministik |

Strategi manajemen managed (reference counting + deteksi siklus vs tracing GC) adalah isu terbuka I-4; semantik
yang terlihat pengguna (nilai, tidak ada aliasing mutasi) tidak bergantung padanya.

## 2. Owned: move dan borrow

```morc
owned struct Handle
    id: Int

a = Handle(id: 1)
b = move a          # a tidak lagi valid
show a.id           # MORC-M001
```

Aturan:

1. Owned tidak pernah disalin implisit. Memindahkan memakai `move`.
2. Setelah `move`, variabel sumber tidak boleh dipakai → `MORC-M001`.
3. Pinjaman: `borrow x` (baca) dan `borrow mut x` (tulis). Pada satu waktu: banyak `borrow` **atau** satu `borrow mut`,
   tidak keduanya → `MORC-M002`.
4. Pinjaman tidak boleh hidup lebih lama dari pemiliknya → `MORC-M004`.
5. Owned dibersihkan saat pemilik keluar dari lingkup (urutan kebalikan deklarasi). Pembersihan kedua atas
   resource yang sama → `MORC-M003`.

Parameter bertipe pinjaman: `make read(f: borrow Handle)`.

## 3. Target keselamatan dan tempat penegakannya

| Ancaman | Mekanisme | Waktu | Status |
|---|---|---|---|
| use-after-free / use-after-move | analisis ownership | compile-time | direncanakan (M5) |
| double-free | model owned + cleanup deterministik | compile-time | direncanakan (M5) |
| out-of-bounds | bounds check | runtime (`MORC-R001`); compile-time bila konstan | direncanakan (M3) |
| null dereference | `null` hanya untuk `Option`, wajib ditangani | compile-time | diimplementasikan (M2; lihat §6) |
| variabel belum diinisialisasi | definite assignment | compile-time (`MORC-S005`) | diimplementasikan (M2; lihat §6) |
| konflik borrowing | aturan §2.3 | compile-time | direncanakan (M5) |
| overflow Int | cek runtime | runtime (`MORC-R004`) | direncanakan (M3) |

## 4. `unsafe`

`unsafe` + blok adalah satu-satunya tempat operasi tanpa jaminan analyzer (FFI, pointer mentah) boleh muncul.
Di luar blok → `MORC-X002`. Profil `strict` dan `sandbox` melarang `unsafe` sepenuhnya (`MORC-X003`).
Blok `unsafe` dilaporkan sebagai peringatan INSIGHT di `morc audit`.

## 5. MORC SENTINEL

### 5.1 Profil

| Profil | Izin default | `unsafe` | Batas sumber daya | Catatan |
|---|---|---|---|---|
| `standard` | tidak dibatasi, tetapi pemakaian tanpa `allow` menghasilkan peringatan | boleh | tidak ada | default |
| `strict` | tolak-semua kecuali `allow` | dilarang | opsional | |
| `server` | tolak-semua kecuali `allow`; input eksternal wajib divalidasi | boleh dengan audit | ya | cocok untuk contoh `09-security` |
| `mobile` | izin mengikuti model izin platform | dilarang | ya | |
| `desktop` | seperti `standard` + izin UI | boleh | opsional | |
| `sandbox` | tolak-semua + isolasi OS | dilarang | wajib | lihat §5.3 |
| `custom` | ditentukan pengguna | ditentukan | ditentukan | berkas profil — format belum ditetapkan |

Profil **tidak boleh** mematikan pemeriksaan dasar (tipe, bounds, null safety, ownership).

### 5.2 Izin

Nama izin: `filesystem` (`.read`, `.write`, `.root`), `network`, `database`, `process`, `env`, `ui`, `clipboard`.
`deny` mengalahkan `allow` pada cakupan yang sama; mendeklarasikan keduanya untuk izin yang sama dalam satu berkas
→ `MORC-X005`. Pemakaian izin yang tidak diberikan: `MORC-X001` (statis bila dapat dibuktikan, selain itu saat
runtime). Contoh uji: `tests/spec/t21-sandbox-fs.morc`.

### 5.3 Sandbox dan jujur soal keterbatasan

`sandbox` HARUS memakai isolasi OS nyata, bukan sekadar deklarasi di sumber. Mekanisme yang akan dievaluasi:
Linux (seccomp-bpf, Landlock, namespace), Windows (AppContainer, Job Object), macOS (App Sandbox),
WebAssembly (capability host). Android/iOS mengandalkan sandbox aplikasi platform.

Sampai mekanisme itu diimplementasikan **dan diuji** pada suatu platform, memilih `sandbox` di platform tersebut
HARUS ditolak dengan `MORC-X006` — bukan diam-diam dijalankan dengan perlindungan lebih lemah.

### 5.4 Lapisan lain

1. **Analisis compiler:** validasi input, ownership, `unsafe`, SQL (lihat DATA).
2. **Proteksi runtime:** tabel izin, batas memori/CPU/file terbuka/ukuran output (`MORC-R003`).
3. **Izin aplikasi:** `allow`/`deny` di atas.
4. **Database:** parameter terikat; query tidak pernah dibentuk dari penggabungan string (`MORC-X004`).
5. **Dependensi:** `morpkg` memverifikasi checksum, lockfile, dan `morc audit` memeriksa kerentanan.

## 6. Keterbatasan yang diketahui

- **Statis (M2):** null safety Option (T003/T002), definite assignment (S005), izin `fs.read` (X001), `allow`/`deny` bentrok (X005),
  `sandbox` ditolak (X006).
- **Dinamis saja (interpreter):** `move` (M001), salinan owned implisit (M005), batas indeks (R001), overflow (R004).
- **Belum ada:** `unsafe` belum dibatasi, konflik `borrow` (M002/M004), pembersihan owned (M003). Analisis ownership statis
  dijadwalkan di M5; baris "Status" tabel §3 untuk ownership tetap rencana.
- Analisis ownership pada kode `unsafe` dan melintasi FFI tidak dijamin.
- Deteksi siklus/GC belum diputuskan (I-4).
- Format profil `custom` dan model izin platform (`mobile`) belum dirinci.
