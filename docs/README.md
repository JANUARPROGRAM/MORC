# Dokumentasi MORC

| Dokumen | Isi |
|---|---|
| [INSTALL.md](INSTALL.md) | memasang di Linux, macOS, Windows, Android (Termux); build dari sumber; pemecahan masalah |
| [LANGUAGE_SPEC.md](LANGUAGE_SPEC.md) | identitas bahasa, tipe, ekspresi, fungsi/kontrak, keputusan desain |
| [SYNTAX_SPEC.md](SYNTAX_SPEC.md) | indentasi & blok, pernyataan, enum/pola, import, SQL, operator, keyword |
| [MEMORY_SECURITY_SPEC.md](MEMORY_SECURITY_SPEC.md) | model memori (value/managed/owned), SENTINEL: profil & izin |
| [DEBUG_DATA_UI_SPEC.md](DEBUG_DATA_UI_SPEC.md) | SQL/database, TRACE (`--debug`), reaktif, rancangan UI, diagnostik |
| [ERROR_CODES.md](ERROR_CODES.md) | semua kode `MORC-xxxx` beserta saran perbaikan |
| [BYTECODE.md](BYTECODE.md) | set instruksi, format `.morcb`, verifier, executable mandiri |
| [V1_SCOPE.md](V1_SCOPE.md) | target v1.0: fitur andalan tiap bahasa → fitur MORC, prioritas, status |
| [ROADMAP.md](ROADMAP.md) | tahap M0–M10 dan statusnya |
| [RELEASING.md](RELEASING.md) | cara menerbitkan rilis lewat GitHub Actions |
| [THIRD_PARTY.md](THIRD_PARTY.md) | pustaka pihak ketiga (SQLite) |

Grammar formal: [`../grammar/morc.ebnf`](../grammar/morc.ebnf) · test: [`../tests/README.md`](../tests/README.md) · contoh: [`../examples/`](../examples/).
