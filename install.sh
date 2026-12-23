#!/bin/sh
# Pemasang MORC — Linux, macOS, dan Android (Termux).
#   curl -fsSL https://raw.githubusercontent.com/JANUARPROGRAM/Morc/main/install.sh | sh
# Variabel opsional:
#   MORC_VERSION      versi rilis, mis. v0.7.0 (default: latest)
#   MORC_INSTALL_DIR  folder tujuan (default: $PREFIX/bin di Termux, selain itu ~/.local/bin)
set -eu

REPO="JANUARPROGRAM/Morc"
VERSION="${MORC_VERSION:-latest}"

die() { echo "morc-install: $*" >&2; exit 1; }

os="$(uname -s)"
arch="$(uname -m)"
case "$os" in
    Linux)  OS=linux ;;
    Darwin) OS=macos ;;
    *) die "OS '$os' tidak didukung oleh skrip ini. Windows: pakai install.ps1. Lihat docs/INSTALL.md" ;;
esac
case "$arch" in
    x86_64|amd64) ARCH=x86_64 ;;
    aarch64|arm64) if [ "$OS" = macos ]; then ARCH=arm64; else ARCH=aarch64; fi ;;
    *) die "arsitektur '$arch' tidak didukung. Build dari sumber: lihat docs/INSTALL.md" ;;
esac
ASSET="morc-$OS-$ARCH"

if [ -n "${MORC_BASE_URL:-}" ]; then
    BASE="$MORC_BASE_URL"
elif [ "$VERSION" = latest ]; then
    BASE="https://github.com/$REPO/releases/latest/download"
else
    BASE="https://github.com/$REPO/releases/download/$VERSION"
fi

if [ -n "${MORC_INSTALL_DIR:-}" ]; then
    DEST="$MORC_INSTALL_DIR"
elif [ -n "${PREFIX:-}" ] && [ -d "$PREFIX/bin" ] && case "$PREFIX" in *com.termux*) true ;; *) false ;; esac; then
    DEST="$PREFIX/bin"
else
    DEST="$HOME/.local/bin"
fi

fetch() { # url -> stdout
    if command -v curl >/dev/null 2>&1; then curl -fsSL "$1"
    elif command -v wget >/dev/null 2>&1; then wget -qO- "$1"
    else die "butuh curl atau wget"; fi
}

sha256_of() {
    if command -v sha256sum >/dev/null 2>&1; then sha256sum "$1" | awk '{print $1}'
    elif command -v shasum >/dev/null 2>&1; then shasum -a 256 "$1" | awk '{print $1}'
    else echo ""; fi
}

TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT

echo "Mengunduh $ASSET ($VERSION) ..."
fetch "$BASE/$ASSET" > "$TMP/$ASSET" || die "gagal mengunduh $BASE/$ASSET"
[ -s "$TMP/$ASSET" ] || die "berkas unduhan kosong"

if fetch "$BASE/SHA256SUMS" > "$TMP/SHA256SUMS" 2>/dev/null && [ -s "$TMP/SHA256SUMS" ]; then
    want="$(awk -v f="$ASSET" '$2 == f || $2 == "*" f {print $1}' "$TMP/SHA256SUMS" | head -n 1)"
    got="$(sha256_of "$TMP/$ASSET")"
    if [ -z "$want" ]; then die "$ASSET tidak tercantum di SHA256SUMS"; fi
    if [ -z "$got" ]; then echo "peringatan: sha256sum/shasum tidak ada, verifikasi dilewati" >&2
    elif [ "$want" != "$got" ]; then die "checksum TIDAK cocok (diharapkan $want, didapat $got) — dibatalkan"
    else echo "Checksum SHA-256 cocok."; fi
else
    echo "peringatan: SHA256SUMS tidak dapat diunduh, verifikasi dilewati" >&2
fi

mkdir -p "$DEST"
mv "$TMP/$ASSET" "$DEST/morc"
chmod +x "$DEST/morc"
if [ "$OS" = macos ]; then xattr -d com.apple.quarantine "$DEST/morc" 2>/dev/null || true; fi

echo "Terpasang: $DEST/morc"
"$DEST/morc" --version || die "binary terpasang tetapi gagal dijalankan (lihat docs/INSTALL.md bagian pemecahan masalah)"
case ":$PATH:" in
    *":$DEST:"*) ;;
    *) echo "Tambahkan ke PATH:  export PATH=\"$DEST:\$PATH\"   (simpan di ~/.profile atau ~/.zshrc)" ;;
esac
