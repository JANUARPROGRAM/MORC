#!/bin/sh
# Uji batas resource dan ketahanan: berkas sumber, import, database, langkah VM, range.
# Pemakaian: tests/run_hardening.sh <morc>
MORC="${1:?path ke binary morc}"
cd "$(dirname "$0")/.." || exit 2
case "$MORC" in /*) ;; *) MORC="$PWD/$MORC" ;; esac
T="$(mktemp -d)"; trap 'rm -rf "$T"' EXIT
WIN=""; case "$(uname -s 2>/dev/null)" in MINGW*|MSYS*|CYGWIN*) WIN=1 ;; esac
# path di DALAM isi program harus berbentuk asli OS (Git Bash tidak mengonversi isi berkas)
if command -v cygpath >/dev/null 2>&1; then NT="$(cygpath -m "$T")"; else NT="$T"; fi
pass=0; fail=0
ok()   { pass=$((pass+1)); echo "PASS  $1"; }
bad()  { fail=$((fail+1)); echo "FAIL  $1: $2"; }
# expect NAME EXPECTED_RC EXPECTED_CODE_OR_TEXT -- cmd...   (cek rc dan teks di stdout+stderr)
expect() {
    name="$1"; rc_want="$2"; text="$3"; shift 4
    out=$("$@" 2>&1); rc=$?
    if [ "$rc" -eq "$rc_want" ] && { [ -z "$text" ] || printf '%s' "$out" | grep -q -- "$text"; }; then ok "$name"
    else bad "$name" "rc=$rc (harapan $rc_want), teks '$text' tidak ditemukan: $(printf '%s' "$out" | head -2 | tr '\n' '|')"; fi
}

# ---- berkas sumber
: > "$T/kosong.morc";                                        expect "sumber kosong diterima" 0 "OK" -- "$MORC" check "$T/kosong.morc"
printf '%1000s' '' > "$T/pas.morc";                          expect "sumber tepat di batas diterima" 0 "OK" -- env MORC_MAX_SOURCE=1000 "$MORC" check "$T/pas.morc"
printf '%1001s' '' > "$T/lebih.morc";                        expect "sumber melebihi batas ditolak" 2 "melebihi batas" -- env MORC_MAX_SOURCE=1000 "$MORC" check "$T/lebih.morc"
printf 'show 1\n' > "$T/ok.morc"
"$MORC" build -c "$T/ok.morc" -o "$T/ok.morcb" >/dev/null;   expect ".morcb melebihi batas ditolak" 2 "melebihi batas" -- env MORC_MAX_BYTECODE=10 "$MORC" "$T/ok.morcb"
printf 'garbage' > "$T/rusak.morcb";                         expect ".morcb rusak ditolak aman" 2 "bukan berkas bytecode" -- "$MORC" "$T/rusak.morcb"
head -c 40 "$T/ok.morcb" > "$T/terpotong.morcb";             expect ".morcb terpotong ditolak aman" 2 "morc:" -- "$MORC" "$T/terpotong.morcb"

# ---- import
mkdir -p "$T/imp"; printf 'x = 1\n' > "$T/imp/kecil.morc"; head -c 2000 /dev/zero | tr '\0' '#' > "$T/imp/besar.morc"
printf 'import "imp/besar.morc"\n' > "$T/m1.morc";           expect "import: berkas melebihi batas" 1 "MORC-S012" -- env MORC_MAX_SOURCE=1000 "$MORC" check "$T/m1.morc"
printf 'import "imp/kecil.morc"\nimport "imp/besar.morc" as b\n' > "$T/m2.morc"; expect "import: total melebihi batas" 1 "MORC-S012" -- env MORC_MAX_IMPORT_TOTAL=1500 "$MORC" check "$T/m2.morc"
printf 'import ""\n' > "$T/m3.morc";                         expect "import: path kosong" 1 "MORC-S012" -- "$MORC" check "$T/m3.morc"
printf 'import "tidak/ada"\n' > "$T/m4.morc";                expect "import: tidak ditemukan" 1 "MORC-S012" -- "$MORC" check "$T/m4.morc"
printf 'import "imp/kecil.txt"\n' > "$T/m5.morc";            expect "import: bukan .morc tidak dibaca" 1 "MORC-S012" -- "$MORC" check "$T/m5.morc"
# di Git Bash `ln -s` menyalin berkas (menyalin /dev/zero = tanpa akhir), jadi dilewati di Windows
if [ -z "$WIN" ] && ln -s /dev/zero "$T/imp/zero.morc" 2>/dev/null; then
    printf 'import "imp/zero.morc"\n' > "$T/m6.morc";        expect "import: symlink ke /dev/zero ditolak (tanpa hang)" 1 "bukan berkas .morc" -- "$MORC" check "$T/m6.morc"
else echo "SKIP  symlink tidak didukung di OS ini"; fi
# rantai dalam (> batas kedalaman 32)
i=1; while [ $i -le 40 ]; do n=$((i+1)); printf 'import "c%s.morc"\n' "$n" > "$T/c$i.morc"; i=$n; done; : > "$T/c41.morc"
printf 'import "c1.morc"\n' > "$T/m7.morc";                  expect "import: rantai terlalu dalam" 1 "terlalu dalam" -- "$MORC" check "$T/m7.morc"
# terlalu banyak modul (> 256)
mkdir -p "$T/banyak"; i=1; : > "$T/m8.morc"; while [ $i -le 300 ]; do : > "$T/banyak/n$i.morc"; printf 'import "banyak/n%s.morc"\n' "$i" >> "$T/m8.morc"; i=$((i+1)); done
expect "import: terlalu banyak modul" 1 "terlalu banyak modul" -- "$MORC" check "$T/m8.morc"
# tidak dapat dibaca (lewati bila root / chmod tidak berpengaruh)
printf 'show 1\n' > "$T/privat.morc"; chmod 000 "$T/privat.morc" 2>/dev/null
if [ "$(id -u 2>/dev/null)" != "0" ] && ! cat "$T/privat.morc" >/dev/null 2>&1; then printf 'import "privat.morc"\n' > "$T/m9.morc"; expect "import: berkas tidak dapat dibaca" 1 "MORC-S012" -- "$MORC" check "$T/m9.morc"
else echo "SKIP  berkas tak terbaca tidak dapat disimulasikan (root/OS)"; fi
chmod 644 "$T/privat.morc" 2>/dev/null

# ---- database
mk_rows() { printf 'database db = connect ":memory:"\nr = sql db:\n    WITH RECURSIVE c(x) AS (SELECT 1 UNION ALL SELECT x + 1 FROM c WHERE x < %s)\n    SELECT x FROM c\nshow len(r)\n' "$1"; }
mk_rows 1000 > "$T/d1.morc";  expect "db: tepat di batas baris diterima" 0 "1000" -- env MORC_MAX_DB_ROWS=1000 "$MORC" "$T/d1.morc"
mk_rows 1001 > "$T/d2.morc";  expect "db: melebihi batas baris ditolak" 1 "MORC-D005" -- env MORC_MAX_DB_ROWS=1000 "$MORC" "$T/d2.morc"
mk_bytes() { printf 'database db = connect ":memory:"\nr = sql db:\n    WITH RECURSIVE c(x) AS (SELECT 1 UNION ALL SELECT x + 1 FROM c WHERE x < %s)\n    SELECT hex(zeroblob(100000)) AS h FROM c\nshow len(r)\n' "$1"; }
mk_bytes 4 > "$T/d3.morc";    expect "db: di bawah batas byte diterima" 0 "4" -- env MORC_MAX_DB_BYTES=1000000 "$MORC" "$T/d3.morc"
mk_bytes 6 > "$T/d4.morc";    expect "db: melebihi batas byte ditolak" 1 "MORC-D005" -- env MORC_MAX_DB_BYTES=1000000 "$MORC" "$T/d4.morc"
printf 'not a database, just text' > "$T/rusak.db"
printf 'database db = connect "%s/rusak.db"\nr = sql db:\n    SELECT 1\n' "$NT" > "$T/d5.morc"; expect "db: berkas database rusak ditolak aman" 1 "MORC-D001" -- "$MORC" "$T/d5.morc"
printf 'database db = connect "%s/tidak/ada/x.db"\n' "$NT" > "$T/d6.morc";   expect "db: path tidak dapat dibuka" 1 "MORC-D004" -- "$MORC" "$T/d6.morc"
printf 'database db = connect ":memory:"\nx = sql db:\n    SELECT * FROM tidak_ada\n' > "$T/d7.morc"; expect "db: statement gagal membersihkan resource" 1 "MORC-D001" -- "$MORC" "$T/d7.morc"

# ---- VM: batas langkah dan range
printf 'while true\n    x = 1\n' > "$T/v1.morc";              expect "vm: loop tak hingga dihentikan --max-steps" 1 "MORC-R003" -- "$MORC" --max-steps 5000 "$T/v1.morc"
printf 'for i in range(0, 5000000)\n    show i\n' > "$T/v2.morc"; expect "range: melebihi batas bawaan" 1 "MORC-R003" -- "$MORC" "$T/v2.morc"
printf 'for i in range(-1, 9223372036854775807)\n    show i\n' > "$T/v3.morc"; expect "range: tanpa overflow bertanda" 1 "MORC-R003" -- "$MORC" "$T/v3.morc"

echo "----"; echo "hardening lulus: $pass  gagal: $fail"
[ "$fail" -eq 0 ]
