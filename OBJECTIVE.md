MORC — Tujuan dan Arah Pengembangan Proyek

Modern Optimized Runtime Compiler

MORC adalah bahasa pemrograman serbaguna independen yang dirancang untuk menggabungkan kemudahan penggunaan, performa, fleksibilitas, keamanan, dan ekosistem pengembangan yang terpadu.

MORC bertujuan menyediakan bahasa yang mudah dipelajari oleh pemula, tetapi tetap memiliki kemampuan yang memadai untuk rekayasa perangkat lunak tingkat lanjut, pemrograman sistem, dan pengembangan aplikasi.

---

1. Visi

MORC bertujuan menjadi bahasa pemrograman yang praktis, andal, serbaguna, dan memiliki identitas sendiri.

Visi jangka panjangnya adalah membuat pengembangan perangkat lunak lebih mudah diakses tanpa mengorbankan kualitas rekayasa, performa, maupun keamanan.

2. Misi

Pengembangan MORC berpedoman pada tujuan berikut:

- Menciptakan bahasa yang mudah dipelajari dan ekspresif.
- Mendukung pemula maupun programmer tingkat lanjut.
- Memiliki spesifikasi bahasa yang konsisten dan dapat dikembangkan.
- Mengutamakan keamanan memori dan praktik pemrograman yang aman.
- Menyediakan perilaku runtime yang dapat diprediksi.
- Mendukung operasi basis data melalui SQL terintegrasi.
- Mengembangkan alat debugging dan diagnostik tingkat lanjut.
- Mendukung pengembangan aplikasi native dan lintas platform.
- Membangun arsitektur compiler yang modular.
- Mengembangkan ekosistem package manager dan perangkat pengembangan sendiri.

3. Prinsip Utama

Kesederhanaan

Sintaks dan fitur bahasa harus mudah dipahami, konsisten, dan praktis.

Keamanan sebagai Standar

Compiler dan runtime harus mencegah kesalahan pemrograman umum sejauh memungkinkan.

Performa

MORC harus mengutamakan kompilasi dan eksekusi yang efisien tanpa mengorbankan kebenaran dan keamanan program.

Fleksibilitas

Bahasa harus mendukung berbagai gaya pemrograman dan kebutuhan aplikasi.

Modularitas

Komponen compiler, runtime, backend, dan perangkat pengembangan harus dapat dipelihara serta dikembangkan secara terpisah.

Transparansi

Diagnostik, perilaku runtime, keterbatasan, dan jaminan keamanan harus didokumentasikan secara jelas.

Keandalan

Setiap fitur yang diimplementasikan harus memiliki pengujian dan dokumentasi yang sesuai.

4. Tujuan Pengembangan Bahasa

MORC dirancang untuk menyediakan:

- Sistem tipe statis dan inferensi tipe.
- Sistem tipe yang konsisten dan dapat dikembangkan.
- Fungsi, struktur, enumerasi, dan pemrograman generik.
- Semantik nilai dan model memori hibrida.
- Mekanisme ownership dan borrowing.
- Penanganan kesalahan yang terstruktur.
- Integrasi SQL secara native.
- Kemampuan pemrograman reaktif.
- Design by Contract.
- Diagnostik compiler yang jelas.

Spesifikasi bahasa harus menjadi acuan utama untuk menentukan perilaku bahasa yang sebenarnya.

5. Tujuan Compiler dan Runtime

MORC dirancang menggunakan arsitektur kompilasi modular.

Arsitektur yang dituju mencakup:

- Lexer dan parser.
- Abstract Syntax Tree (AST).
- Analisis semantik.
- Pemeriksaan tipe.
- Analisis memori.
- Analisis keamanan.
- Intermediate Representation (IR).
- Pipeline optimasi.
- Backend compiler modular.
- Runtime dan mesin virtual.

Target kompilasi yang direncanakan:

- Backend C.
- MORC Bytecode VM.
- Kompilasi native teroptimasi.
- WebAssembly.
- Backend khusus platform.

Setiap target akan dikembangkan secara bertahap.

6. Tujuan Keamanan Memori

Keamanan memori merupakan salah satu prioritas utama MORC.

MORC bertujuan menyediakan mekanisme untuk:

- Mencegah use-after-free.
- Mencegah double-free.
- Melakukan pemeriksaan batas memori.
- Menyediakan null safety.
- Mendeteksi nilai yang belum diinisialisasi.
- Mengelola pembersihan resource secara deterministik.
- Menyediakan aturan ownership dan borrowing yang aman.

Jaminan keamanan harus didukung implementasi dan pengujian nyata, bukan sekadar deklarasi dalam spesifikasi.

7. Tujuan Keamanan — MORC SENTINEL

MORC SENTINEL merupakan arsitektur keamanan yang direncanakan untuk bahasa MORC.

Tujuannya mencakup:

- Analisis keamanan pada tingkat compiler.
- Perlindungan runtime.
- Pengelolaan izin aplikasi.
- Kontrol akses filesystem dan jaringan.
- Operasi basis data yang aman.
- Audit dependensi.
- Pembatasan penggunaan resource.
- Penanganan operasi tidak aman secara eksplisit.

Profil keamanan harus dapat menyesuaikan kebutuhan berbagai jenis aplikasi tanpa menonaktifkan pemeriksaan keamanan dasar.

8. Tujuan Basis Data — MORC DATA

MORC DATA bertujuan menyediakan kemampuan basis data yang terintegrasi langsung dengan bahasa.

Kemampuan yang direncanakan:

- Sintaks SQL native.
- Parameterized query.
- Pengelolaan transaksi.
- Diagnostik basis data.
- Pelacakan query.
- Dukungan SQLite.
- Kemampuan menambahkan backend basis data lain pada masa mendatang.

Pengikatan parameter yang aman harus diutamakan daripada menyusun query secara langsung menggunakan input yang tidak tepercaya.

9. Tujuan Debugging — MORC TRACE

MORC TRACE merupakan sistem debugging tingkat lanjut yang direncanakan untuk MORC.

Kemampuan jangka panjangnya mencakup:

- Breakpoint.
- Eksekusi langkah demi langkah.
- Pemeriksaan variabel.
- Pemeriksaan call stack.
- Pemeriksaan exception.
- Linimasa peristiwa.
- Eksekusi mundur.
- Time-travel debugging.
- Deterministic replay.

Keandalan replay harus memperhitungkan input eksternal, waktu, nilai acak, penjadwalan, dan operasi I/O.

Informasi sensitif harus dilindungi dalam rekaman debugging.

10. Tujuan Pengembangan Aplikasi

MORC bertujuan mendukung pengembangan aplikasi melalui dua pendekatan UI yang saling melengkapi.

Native UI

- Integrasi antarmuka native platform.
- Adapter khusus platform.
- Akses terhadap kemampuan native aplikasi.

Cross-platform MORC UI

- Sistem widget terpadu.
- Mesin layout.
- Reactive state.
- Penanganan event.
- Animasi.
- Aksesibilitas.
- Sistem tema.
- Rendering khusus.

Tujuan jangka panjangnya adalah memungkinkan pengembangan aplikasi tanpa mewajibkan pengguna menulis bahasa khusus platform untuk alur kerja MORC pada umumnya.

11. Ekosistem Pengembangan

Ekosistem MORC yang direncanakan mencakup:

- Standard library.
- Package manager ("morpkg").
- Diagnostik compiler ("MORC INSIGHT").
- Perangkat pengembangan ("MORC LIVE").
- Debugger tingkat lanjut ("MORC TRACE").
- Perangkat keamanan ("MORC SENTINEL").
- Perangkat dokumentasi.
- Infrastruktur pengujian.
- Package registry.

Seluruh komponen ekosistem harus berkembang sejalan dengan bahasa MORC.

12. Target Platform

Target platform jangka panjang:

- Android.
- Windows.
- Linux.
- macOS.
- iOS.
- WebAssembly.

Dukungan platform harus dikembangkan secara bertahap dan dibuktikan melalui proses build serta pengujian nyata.

Platform yang masih direncanakan tidak boleh dinyatakan sebagai platform yang sudah didukung.

13. Standar Rekayasa Perangkat Lunak

Pengembangan MORC harus mengikuti standar berikut:

1. Mempertahankan arsitektur yang jelas dan terdokumentasi.
2. Menjaga fungsionalitas yang sudah berjalan, kecuali terdapat alasan kuat untuk mengubahnya.
3. Mengimplementasikan fungsi nyata, bukan sekadar placeholder.
4. Menguji perubahan yang relevan sebelum menyatakannya selesai.
5. Mempertahankan pengujian regresi.
6. Melakukan pengujian keamanan pada komponen penting.
7. Mendokumentasikan keterbatasan yang diketahui.
8. Menjaga konsistensi antara spesifikasi dan implementasi.
9. Menghindari klaim kompatibilitas dan performa tanpa bukti.
10. Mempertahankan prosedur build dan pengujian yang dapat direproduksi.

14. Filosofi Pengembangan

MORC harus dikembangkan secara bertahap.

Setiap komponen utama harus memiliki:

- Tujuan yang jelas.
- Spesifikasi teknis.
- Rencana implementasi.
- Pengujian fungsional.
- Pertimbangan keamanan.
- Dokumentasi.
- Status penyelesaian yang jelas.

Ketepatan, keamanan, dan kemudahan pemeliharaan lebih diutamakan daripada menambahkan fitur secara terburu-buru.

15. Tujuan Akhir

Tujuan akhir MORC adalah membangun bahasa pemrograman yang benar-benar independen, berfungsi, aman, dan dapat dikembangkan.

MORC tidak hanya bertujuan meniru bahasa pemrograman yang sudah ada. MORC harus memiliki identitas, fondasi teknis, prinsip rekayasa, dan ekosistemnya sendiri.

MORC — Bangun bahasa. Bangun ekosistem. Bangun dengan benar.
