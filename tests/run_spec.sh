#!/bin/sh
# Spec tests MORC.
#  - kategori L,P,S,T,X : ditolak statis oleh `morc check`
#  - kategori M,C,R dan keluaran .out : dijalankan dalam 4 cara yang harus sama hasilnya:
#      vm (morc x.morc), interpreter (--interp), bytecode (build -c lalu jalankan .morcb),
#      executable mandiri (build lalu jalankan binary-nya)
# Pemakaian: [MORC_RUNNER=qemu-aarch64-static] tests/run_spec.sh [jalur/ke/morc]
MORC="${1:-build/morc}"
cd "$(dirname "$0")/.." || exit 2
case "$MORC" in /*) ;; *) MORC="$PWD/$MORC" ;; esac
rm -f morc_spec_t98.db
TMP=$(mktemp -d); trap 'rm -rf "$TMP" morc_spec_t98.db' EXIT
pass=0; fail=0

first_diag() { # stderr -> "KODE line N"
    code=$(printf '%s\n' "$1" | sed -n 's/^error\[\(MORC-[A-Z][0-9]*\)\].*/\1/p' | head -1)
    line=$(printf '%s\n' "$1" | sed -n 's/.*--> [^:]*:\([0-9]*\):[0-9]*$/\1/p' | head -1)
    printf '%s line %s' "$code" "$line"
}

# variant LABEL SRC KIND WANT  -- CMD...   (KIND = out|err)
variant() {
    label="$1"; kind="$3"; want="$4"; shift 5
    out=$("$@" 2>"$TMP/err"); rc=$?
    err=$(cat "$TMP/err")
    if [ "$kind" = out ]; then
        if [ "$rc" -eq 0 ] && [ "$out" = "$want" ]; then return 0; fi
        echo "      [$label] keluaran/rc berbeda (rc=$rc): '$(printf '%s' "$out" | head -3 | tr '\n' '|')' $(printf '%s' "$err" | head -2 | tr '\n' ' ')"
        return 1
    fi
    got=$(first_diag "$err")
    if [ "$rc" -eq 1 ] && [ "$got" = "$want" ]; then return 0; fi
    echo "      [$label] harapan '$want', dapat '$got' (rc=$rc)"
    return 1
}

run_all_variants() { # SRC KIND WANT ; mengembalikan 0 bila semua varian cocok
    src="$1"; kind="$2"; want="$3"; bad=0
    variant vm "$src" "$kind" "$want" -- "$MORC" "$src" || bad=1
    variant interp "$src" "$kind" "$want" -- "$MORC" run --interp "$src" || bad=1
    if "$MORC" build -c "$src" -o "$TMP/t.morcb" >/dev/null 2>&1; then
        variant bytecode "$src" "$kind" "$want" -- "$MORC" "$TMP/t.morcb" || bad=1
    else echo "      [bytecode] build -c gagal"; bad=1; fi
    if "$MORC" build "$src" -o "$TMP/t.exe" >/dev/null 2>&1; then
        variant exe "$src" "$kind" "$want" -- $MORC_RUNNER "$TMP/t.exe" || bad=1
    else echo "      [exe] build gagal"; bad=1; fi
    return $bad
}

for src in tests/spec/*.morc; do
    base="${src%.morc}"
    if [ -f "$base.err" ]; then
        want=$(tr -d '\n' < "$base.err")
        cat_letter=$(printf '%s' "$want" | sed 's/MORC-\(.\).*/\1/')
        case "$cat_letter" in
            L|P|S|T|X)
                err=$("$MORC" check "$src" 2>&1 >/dev/null); rc=$?
                got=$(first_diag "$err")
                if [ "$rc" -eq 1 ] && [ "$got" = "$want" ]; then pass=$((pass+1)); echo "PASS  $src ($want, statis)"
                else fail=$((fail+1)); echo "FAIL  $src: harapan '$want', dapat '$got' (rc=$rc)"; fi ;;
            *)
                case "$want" in MORC-D002*) cmd=check; err=$("$MORC" check "$src" 2>&1 >/dev/null); rc=$?; got=$(first_diag "$err"); if [ "$rc" -eq 1 ] && [ "$got" = "$want" ]; then pass=$((pass+1)); echo "PASS  $src ($want, statis)"; else fail=$((fail+1)); echo "FAIL  $src: harapan '$want', dapat '$got'"; fi; continue ;; esac
                if run_all_variants "$src" err "$want"; then pass=$((pass+1)); echo "PASS  $src ($want, 4 varian)"
                else fail=$((fail+1)); echo "FAIL  $src"; fi ;;
        esac
    else
        want=$(cat "$base.out")
        if run_all_variants "$src" out "$want"; then pass=$((pass+1)); echo "PASS  $src (keluaran, 4 varian)"
        else fail=$((fail+1)); echo "FAIL  $src"; fi
    fi
done

# Contoh: 11 (UI) belum bisa dijalankan -> harus berhenti dengan MORC-R005.
for src in examples/*.morc; do
    case "$src" in
        examples/11-*)
            err=$("$MORC" "$src" 2>&1 >/dev/null); rc=$?
            if [ "$rc" -eq 1 ] && printf '%s' "$err" | grep -q 'MORC-R005'; then pass=$((pass+1)); echo "PASS  $src (parse+sema OK; runtime: R005 belum diimplementasikan)"
            else fail=$((fail+1)); echo "FAIL  $src"; echo "$err"; fi ;;
        *)
            a=$("$MORC" "$src" 2>&1); ra=$?
            b=$("$MORC" run --interp "$src" 2>&1); rb=$?
            if [ "$ra" -eq 0 ] && [ "$rb" -eq 0 ] && [ "$a" = "$b" ]; then pass=$((pass+1)); echo "PASS  $src (vm == interpreter)"
            else fail=$((fail+1)); echo "FAIL  $src (rc vm=$ra interp=$rb)"; echo "$a"; echo "$b"; fi ;;
    esac
done

echo "----"
echo "lulus: $pass  gagal: $fail"
[ "$fail" -eq 0 ]
