# Perangkat lunak pihak ketiga

## SQLite 3.52.0 — `third_party/sqlite/sqlite3.c`, `sqlite3.h`

- Lisensi: **domain publik** (https://www.sqlite.org/copyright.html).
- Sumber: amalgamation `sqlite-autoconf-3520000` yang dibundel di paket npm `sqlite3@6.0.1`
  (`SQLITE_SOURCE_ID 2026-03-06 16:01:44 557aeb43869d3585137b17690cb3b64f7de6921774daae9e56403c3717dceab6`).
- **Belum diverifikasi terhadap sqlite.org** (domain itu tidak dapat dijangkau dari lingkungan pembuatan). Sebelum rilis publik,
  bandingkan hash `sqlite3.c`/`sqlite3.h` dengan amalgamation resmi 3.52.0 di https://www.sqlite.org/download.html.
- Dikompilasi dengan: `SQLITE_THREADSAFE=0`, `SQLITE_OMIT_LOAD_EXTENSION`, `SQLITE_OMIT_SHARED_CACHE`, `SQLITE_DQS=0`,
  `SQLITE_OMIT_DEPRECATED`, `SQLITE_TEMP_STORE=2` (tanpa thread, tanpa `dlopen`, tanpa file sementara — cocok untuk binary statis dan Android).
