# MORC v1.0 — apa yang dimaksud "semua fitur"

Menggabungkan **semua** fitur C, C++, Rust, JavaScript, Python, Go, Java, Kotlin, dan SQL tidak mungkin: sebagian saling
bertabrakan (pointer mentah C vs. keamanan memori Rust, pewarisan ganda C++ vs. kesederhanaan Go) dan tiap bahasa itu dibangun
tim besar selama bertahun-tahun. Strategi MORC: **ambil kekuatan andalan tiap bahasa, tiru yang cocok, dan jujur soal yang dibuang.**
v1.0 = semua baris **P0** di bawah selesai, punya spesifikasi + test, dan lulus kriteria di bagian akhir.

Status: ✅ ada dan teruji · 🟡 sebagian · ⬜ belum. Tahap merujuk `ROADMAP.md`.

## Kekuatan andalan → fitur MORC

### C — cepat, dekat mesin, runtime kecil, ABI/FFI
| Fitur | Pri | Tahap | Status |
|---|---|---|---|
| Kompilasi ke kode native (lewat backend C → `cc`/`clang`) | P0 | M4 | ⬜ |
| Executable mandiri tanpa dependensi | P0 | M3 | ✅ Linux/macOS/Windows (bytecode ditempel ke binary `morc`; kode mesin menyusul di M4) |
| Integer ukuran tetap (`Int8…Int64`, `UInt8…UInt64`) + operator bit (`& \| ^ << >>`) | P0 | M2 | ⬜ |
| `unsafe`: pointer mentah, akses memori langsung, dibatasi blok `unsafe` | P1 | M5 | ⬜ |
| FFI ke C (`extern "C"`) | P1 | M4 | ⬜ |

### C++ — abstraksi tanpa biaya, RAII, generik
| Fitur | Pri | Tahap | Status |
|---|---|---|---|
| Generik dengan monomorfisasi (tanpa biaya runtime) | P0 | M2/M4 | ⬜ |
| RAII: pembersihan deterministik (`drop`) untuk tipe `owned` | P0 | M5 | ⬜ |
| Overloading operator lewat trait (`Add`, `Eq`, `Ord`, …) | P1 | M2 | ⬜ |
| Namespace/modul | P0 | M2 | ✅ (`import`, nama privat `_`) |
| Template metaprogramming, pewarisan ganda, preprocessor | — | — | **sengaja tidak ditiru** |

### Rust — performa + keamanan memori tanpa GC, ADT, trait
| Fitur | Pri | Tahap | Status |
|---|---|---|---|
| **Performa ala Rust**: tipe statis penuh, tanpa GC, kode native teroptimasi | P0 | M2+M4+M5 | ⬜ (lihat "Performa" di bawah) |
| Ownership + borrow checker statis (`move`, `borrow`, `borrow mut`) | P0 | M5 | 🟡 (dinamis saja) |
| `enum` dengan data + `match` mendalam + pemeriksaan kelengkapan | P0 | M2 | ✅ |
| `trait` + `impl` (polimorfisme statis/dinamis) | P0 | M2 | ⬜ (diparsing) |
| `Result<T,E>` + operator `?` untuk propagasi error | P0 | M2 | ⬜ |
| Imutabilitas (`const`), tanpa `null` di tipe biasa | P0 | M2 | ✅ |
| Anotasi lifetime eksplisit | — | — | **tidak ditiru** (diinferensi/disederhanakan) |

### JavaScript — fungsi kelas-satu, async, data literal
| Fitur | Pri | Tahap | Status |
|---|---|---|---|
| Fungsi kelas-satu, lambda, closure | P0 | M3 | ⬜ |
| `async`/`await` + event loop | P1 | M8 | ⬜ |
| Literal objek/array/map, interpolasi string, modul | P0 | M1–M2 | ✅ |
| Destructuring (`[a, b] = …`, `{x, y} = …`) | P1 | M2 | 🟡 (ada di pola `match`) |
| Pewarisan prototipe, `this` dinamis, koersi tipe implisit | — | — | **tidak ditiru** |

### Python — keterbacaan, produktivitas, "baterai disertakan"
| Fitur | Pri | Tahap | Status |
|---|---|---|---|
| Sintaks berbasis indentasi, REPL (`morc` tanpa argumen) | P0 | M1/M9 | 🟡 (indentasi ✅, REPL ⬜) |
| Comprehension (`[x*2 for x in xs if …]`), iterator/generator | P1 | M3 | ⬜ |
| `try`/`except`-style penanganan error | P0 | M2 | ⬜ |
| Pustaka standar luas (string, koleksi, file, waktu, JSON, regex, matematika) | P0 | M9 | ⬜ |
| Metaclass, monkey-patching, `eval` | — | — | **tidak ditiru** |

### Go — sederhana, konkurensi mudah, tooling bawaan
| Fitur | Pri | Tahap | Status |
|---|---|---|---|
| Goroutine ringan + channel | P0 | M8 | ⬜ |
| `defer` | P1 | M3 | ⬜ |
| Antarmuka struktural (`trait` tanpa deklarasi `impl` eksplisit untuk tipe lokal) | P2 | M2 | ⬜ |
| Tooling bawaan: `morc fmt`, `morc test`, `morc doc`, `morc lint`, `morc audit` | P0 | M9 | ⬜ |
| Satu binary hasil build, pemasangan sederhana (`curl … | sh`, `irm … | iex`) | P0 | M3/M9 | ✅ |

### Java — ekosistem, portabilitas, tipe berorientasi objek
| Fitur | Pri | Tahap | Status |
|---|---|---|---|
| Portabilitas bytecode (`.morcb` jalan di mana ada VM) | P0 | M3 | ✅ |
| `struct` + `impl` + `trait` untuk objek (komposisi, **bukan** pewarisan implementasi) | P0 | M2 | 🟡 (`struct` ✅) |
| Exception terstruktur (`try/catch/finally`) | P0 | M2 | ⬜ |
| Thread + sinkronisasi (mutex/atomik) | P1 | M8 | ⬜ |
| Paket/manajer dependensi (`morpkg`) | P1 | M9 | ⬜ |
| Reflection, class loader, pewarisan implementasi | — | — | **tidak ditiru** |

### Kotlin — ringkas, aman null, ekspresif
| Fitur | Pri | Tahap | Status |
|---|---|---|---|
| Null safety (`T?`, `??`, penyempitan tipe) | P0 | M2 | ✅ |
| Sealed class = `enum` + `match` | P0 | M2 | ✅ |
| Argumen bernama ✅, **argumen default**, data class (eq/copy/toString otomatis untuk `struct`) | P1 | M2 | 🟡 |
| Lambda dengan trailing syntax, fungsi ekstensi | P1 | M3 | ⬜ |
| Coroutine (`async` ringan) | P1 | M8 | ⬜ |

### SQL — query sebagai bagian bahasa
| Fitur | Pri | Tahap | Status |
|---|---|---|---|
| Blok `sql` native + parameter terikat `:nama` | P0 | M6 | ✅ |
| Eksekusi nyata (SQLite), hasil = Array<record> | P0 | M6 | ✅ |
| Validasi skema saat kompilasi, hasil bertipe statis | P0 | M6 | ⬜ |
| Transaksi (`transaction`: commit, rollback saat galat), `database`/`connect` | P0 | M6 | ✅ (tanpa savepoint/bersarang) |
| Pencegahan SQL injection by-construction (hanya parameter terikat) | P0 | M6 | ✅ (ada test) |

### Fitur khas MORC (di luar sembilan bahasa)
| Fitur | Tahap | Status |
|---|---|---|
| SENTINEL: profil keamanan + izin `allow`/`deny` (izin `database` ✅, `filesystem.read` ✅) | M6 | 🟡 |
| TRACE: debugger time-travel (record/replay/reverse) | M7 | 🟡 (`--debug` dasar) |
| UI deklaratif + reactive (`state`/`computed`) | M8 | 🟡 (reactive ✅, UI ⬜) |
| Diagnostik berkode `MORC-xxxx` dengan saran perbaikan | M1 | ✅ |
| Rilis lintas-OS otomatis (Linux x86-64/ARM64, macOS arm64/x86-64, Windows x86-64) lewat GitHub Actions | M3 | ✅ |

## Performa — jujur soal "ngebut ala Rust"

Kecepatan Rust datang dari **kombinasi**: tipe statis lengkap, monomorfisasi, tanpa GC (ownership), dan optimizer LLVM. Ini tidak bisa
"ditempelkan" ke VM saat ini (yang masih ~1,4× interpreter pohon-AST). Jalurnya:

1. **M2:** tipe statis penuh pada subset "terketik" (generik, trait, integer ukuran tetap) agar dapat dikompilasi tanpa pemeriksaan tipe runtime.
2. **M4:** backend C: IR terketik → kode C → `cc`/`clang -O2`; optimizer compiler C yang dipakai ulang.
3. **M5:** ownership statis agar tidak perlu GC atau pelacakan referensi.
4. **Pengukuran:** benchmark tetap (fib, n-body, spectral-norm, sort, concat string) dibandingkan dengan C, Rust, Go, Python.
   **Target (belum terukur, bukan janji):** subset terketik ≤ 3× waktu C pada kernel numerik; ≥ 20× lebih cepat dari Python.
   Angka akan dilaporkan apa adanya, termasuk bila meleset.

## Kriteria v1.0 selesai

1. Semua baris **P0** berstatus ✅ dengan spesifikasi, implementasi, test, dan daftar keterbatasan.
2. Suite konformansi ≥ 500 test; dijalankan di Linux x86-64 dan ARM64 (perangkat nyata, bukan hanya emulator), tanpa temuan sanitizer.
3. Benchmark §Performa terukur dan dipublikasikan.
4. Jaminan keamanan memori untuk subset *safe* dirumuskan persis (apa yang dijamin, apa yang tidak) dan di-fuzz.
5. Spesifikasi dibekukan: perubahan setelah 1.0 mengikuti aturan kompatibilitas tertulis.
6. Pustaka standar minimum + `morc fmt/test/doc/lint` + `morpkg` dasar.
7. Lisensi dipilih; dokumentasi lengkap.

## Urutan kerja yang disarankan

`M2` (trait, generik, `Result`/`?`, exception, integer ukuran tetap) → `M3` (closure/lambda, defer, comprehension, optimasi VM, GC opsional)
→ `M6` (SQLite — paling cepat memberi fitur khas) → `M5` (ownership statis) → `M4` (backend C/native) → `M7` (TRACE penuh)
→ `M8` (konkurensi, async, UI) → `M9` (stdlib + tooling + paket) → `M10` (stabilisasi, spec freeze, rilis 1.0).
Setiap langkah dirilis sebagai versi kecil dengan test, bukan satu lompatan besar.
