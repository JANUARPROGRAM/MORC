# MORC — TRACE, DATA, UI, REACTIVE, INSIGHT (v0.7)

Status: §1 DATA (SQLite) dan §3 REACTIVE (`state`/`computed`) **diimplementasikan**; §2 TRACE **sebagian** (`--debug`); §4 UI dan §6 LIVE adalah **rancangan**.

## 1. MORC DATA — SQL native

```morc
database app = connect "app.db"          # ":memory:" = database sementara
minimum_age = 18

users = sql app:
    SELECT id, name, age
    FROM users
    WHERE age >= :minimum_age

for user in users
    show "{user.name} ({user.age})"

transaction app:                         # BEGIN ... COMMIT; error di dalamnya = rollback
    sql app:
        UPDATE users SET age = age + 1 WHERE id = :id
```

**Status (v0.7): diimplementasikan di VM, interpreter, `.morcb`, dan executable mandiri** dengan SQLite 3.52 bawaan (`docs/THIRD_PARTY.md`).

- `database nama = connect "path"` membuka (atau membuat) database SQLite; butuh izin `database` (`MORC-X001` bila profil menolak,
  dicek **statis** sebelum program jalan). Koneksi ditutup otomatis saat program selesai. `PRAGMA foreign_keys` dinyalakan.
- `sql nama:` + blok SQL mentah. Boleh berisi **beberapa pernyataan** (`;`); nilai balik = hasil pernyataan terakhir:
  - pernyataan yang menghasilkan kolom (`SELECT`, `... RETURNING`) → **Array berisi record** (`row.nama_kolom`); `INTEGER`→`Int`, `REAL`→`Float`,
    `TEXT`→`String`, `NULL`→`null`, `BLOB`→`String` (byte mentah). Gunakan `AS` untuk kolom hasil ekspresi (`COUNT(*) AS total`).
  - selain itu (`INSERT/UPDATE/DELETE/CREATE...`) → `Int` jumlah baris terdampak.
- **Parameter terikat `:nama`**: nilai diambil dari variabel pada saat itu dan dikirim sebagai parameter SQLite — **tidak pernah**
  digabung ke teks query, jadi injeksi SQL tidak mungkin lewat nilai (ada test `t92`). Tipe yang bisa diikat: `Int`, `Float`, `Bool` (→0/1),
  `String`, `null`. Variabel tidak ada → `MORC-D002` (statis); gaya `?`, `@x`, `$x` ditolak (`MORC-D002`).
- Galat SQL (sintaks, tabel/kolom tidak ada, constraint) → `MORC-D001` dengan pesan SQLite, di baris `sql`; koneksi gagal → `MORC-D004`.
- `transaction nama:` + blok: `BEGIN`, isi blok, `COMMIT`. Bila terjadi galat/program berhenti di dalamnya, SQLite me-**rollback** otomatis
  (terbukti: transfer saldo yang gagal di tengah tidak mengubah data). `give`/`stop`/`skip` yang keluar dari blok ditolak (`MORC-S014`).

**Belum ada:** validasi skema saat kompilasi (`MORC-D003`; kolom/tabel salah baru ketahuan saat jalan sebagai `D001`), tipe hasil `Rows` khusus
(sekarang `Array<record>` bertipe `Any` di pemeriksa statis), streaming baris (seluruh hasil dimuat ke memori), savepoint/transaksi bersarang,
PostgreSQL/MySQL, pool koneksi, dan penyaringan `sql` dari data sensitif di TRACE.

## 2. MORC TRACE — debugger

> **Status implementasi (v0.4):** hanya `morc --debug file.morc`, yang mencetak peristiwa `program.start/end`, `call.enter/exit`,
> `var.assign`, `branch`, `loop.iter`, `show` dalam teks biasa ke stderr. **Belum ada:** `--record`, `--replay`, `--reverse`,
> berkas `.trace`, step/breakpoint interaktif, penyaringan data sensitif (§2.5), dan event lain di §2.3. Bagian di bawah adalah rancangan.

### 2.1 Perintah (rencana)

```
morc debug                       # sesi interaktif
morc debug --record              # merekam ke session.trace
morc debug --replay session.trace
morc debug --reverse             # eksekusi mundur pada sesi rekaman/replay
```

### 2.2 Model event

Setiap event adalah objek dengan field:

| Field | Arti |
|---|---|
| `seq` | nomor urut monoton (u64) |
| `thread` | id thread logis (0 pada M0) |
| `kind` | jenis event (tabel §2.3) |
| `loc` | `berkas:baris:kolom` |
| `data` | muatan khusus jenis |

### 2.3 Jenis event

`program.start`, `program.end`, `call.enter`, `call.exit`, `var.assign`, `branch` (cabang yang diambil), `loop.iter`,
`show`, `move`, `drop`, `exception`, `contract.fail`, `sql.query`, `input.external`, `time.read`, `random.read`,
`io.read`, `io.write`, `schedule.switch`, `ui.event`, `state.change`.

### 2.4 Format berkas `.trace` (draft)

Baris pertama: header JSON `{"magic":"MORCTRC","version":1,"source_sha256":"...","profile":"...","platform":"..."}`.
Baris berikutnya: satu event JSON per baris (NDJSON). Format biner ringkas dapat ditambahkan setelah semantik stabil.

### 2.5 Replay deterministik dan time-travel

- **Sumber nondeterminisme yang HARUS direkam:** input eksternal (stdin, file, jaringan, SQL hasil), waktu, random, penjadwalan thread,
  I/O. Nilai yang direkam disimpan sebagai event `input.external` / `time.read` / `random.read` / `io.read`.
- Jika sebuah sumber nondeterministik **tidak** direkam/dikendalikan, TRACE HARUS menandai sesi sebagai
  `replay_unsafe` dan menolak janji determinisme (`--replay` menampilkan peringatan, bukan hasil palsu).
- **Eksekusi mundur** dilakukan dengan checkpoint berkala + replay maju, bukan log undo penuh.
- **Penyaringan data sensitif:** variabel bertanda `secret`, parameter terikat SQL, dan nilai dari izin `env`
  dicatat sebagai `«redacted»` (hanya tipe dan panjang). Aturan penamaan tambahan dapat dikonfigurasi.

## 3. MORC REACTIVE

```morc
state count = 0
computed doubled = count * 2
```

- `computed` dihitung malas dan di-cache; nilainya diinvalidasi ketika `state` yang menjadi dependensinya berubah.
- Siklus dependensi antar `computed` → error saat kompilasi (`MORC-S008`).
- Penugasan langsung ke `computed` → `MORC-S007`. Spesifikasi uji: `tests/spec/t10-reactive.morc`.
- Setiap perubahan `state` menghasilkan event `state.change`.

## 4. MORC UI

### 4.1 Arsitektur modular

```
Sumber MORC (app/window/widget)
   → Pohon widget deklaratif
   → Layout engine (satu implementasi, dipakai bersama)
   → Antarmuka UIBackend
        ├─ Native adapter   (widget asli platform)
        └─ MORC UI renderer (widget + gambar milik MORC)
```

`UIBackend` menyediakan: buat/hancurkan window, terapkan diff pohon widget, kirim event input, gambar primitif
(untuk custom drawing), dan keluarkan pohon aksesibilitas. Kedua backend WAJIB menghasilkan pohon aksesibilitas.

### 4.2 Fitur

Window, layout (`column`, `row`), widget (`text`, `button`, ...), reactive state, event handling, animasi,
aksesibilitas, tema, custom drawing, hot reload (via MORC LIVE).

### 4.3 Batasan

- Pengguna MORC tidak wajib menulis Java/Kotlin; adapter platform boleh memakainya secara internal.
- Platform UI pertama ditetapkan pada tahap M8 (lihat ROADMAP); sampai saat itu `app`/`window` diparsing tetapi belum dijalankan (`MORC-R005`).
- Binding UI ke `state` memakai mekanisme REACTIVE (§3); handler `button` yang meng-assign `state` memicu render ulang.

## 5. MORC INSIGHT — diagnostik

Setiap diagnostik memiliki: kode (`MORC-<kategori><nnn>`), lokasi sumber, penjelasan, saran perbaikan, dan
peringatan keamanan bila relevan. Bentuk keluaran:

```
error[MORC-L001]: tab tidak diperbolehkan untuk indentasi
 --> tests/spec/t13-tab-indent.morc:2:1
  |
2 |     show 1
  | ^^^^
  = bantuan: gunakan 4 spasi untuk setiap level indentasi
```

(Keluaran di atas adalah keluaran nyata `morc check`; tab ditampilkan sebagai 4 spasi.)

Daftar kode lengkap: `ERROR_CODES.md`. Mode mesin (`--format json`) direncanakan.

## 6. MORC LIVE (rencana)

File watcher, kompilasi inkremental, pratinjau UI, hot reload, inspektor TRACE. Tidak ada spesifikasi rinci pada M0.
