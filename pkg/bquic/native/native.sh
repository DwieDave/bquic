#!/bin/sh
# Builds the C libraries bquic links, static, from OpenSSL's pinned source into ./macos or ./linux.
# What it builds is in the repository. ./linux holds the libraries for x86-64 and for arm64 side by side; a run replaces
# those of the processor it runs on. It does nothing when they are already what this file describes.
# OpenSSL is built with openssl.patch, see README.md.
# Needs a C compiler, make, patch, perl, curl and tar: on macOS that is Xcode's command line tools.
set -eu
cd "$(dirname "$0")"
here=$PWD

OPENSSL=3.5.10
OPENSSL_SHA256=809c73022dfbda5dc7c6c6908cb838d59cbbace61c02f4e6b5cbf0b3c456ca03
# Before 3.3.1 SSL_free_buffers could free what was still in use (CVE-2024-4741).
[ "$(printf '%s\n' 3.3.1 "$OPENSSL" | sort -V | head -1)" = 3.3.1 ] || { echo "OpenSSL $OPENSSL is older than 3.3.1" >&2; exit 1; }

# Blood's manifest tells macOS from Linux but not one processor from another, so on Linux the names do, see tls.c.
case "$(uname -s) $(uname -m)" in
    Darwin*) os=macos cpu= ;;
    "Linux x86_64") os=linux cpu=-x86_64 ;;
    "Linux aarch64") os=linux cpu=-arm64 ;;
    *) echo "only for macOS and for Linux on x86-64 and arm64" >&2; exit 1 ;;
esac
recipe=$(cat native.sh openssl.patch | cksum)
want="$(uname -m) $recipe"
[ "$(cat "$os/built$cpu" 2>/dev/null)" = "$want" ] && exit 0

work=$(mktemp -d "${TMPDIR:-/tmp}/bquic-native.XXXXXX")
trap 'rm -rf "$work"' EXIT
jobs=$(getconf _NPROCESSORS_ONLN)
# The oldest macOS Blood builds for.
export MACOSX_DEPLOYMENT_TARGET=15.0
# No date of the build in the libraries: 2026-12-01, OpenSSL $OPENSSL's own.
export SOURCE_DATE_EPOCH=1796083200 ZERO_AR_DATE=1

fetch() { # url, sha256, file
    echo "fetching $1"
    curl -fsSL "$1" -o "$work/$3"
    if command -v sha256sum >/dev/null; then sum=$(sha256sum "$work/$3"); else sum=$(shasum -a 256 "$work/$3"); fi
    [ "${sum%% *}" = "$2" ] || { echo "$1: sha256 is ${sum%% *}, not $2" >&2; exit 1; }
    tar -xf "$work/$3" -C "$work"
}
quietly() { "$@" > "$work/log" 2>&1 || { tail -40 "$work/log" >&2; exit 1; }; }

fetch "https://github.com/openssl/openssl/releases/download/openssl-$OPENSSL/openssl-$OPENSSL.tar.gz" "$OPENSSL_SHA256" openssl.tar.gz
# Every line around a change has to be as expected.
quietly patch -p1 -F0 -d "$work/openssl-$OPENSSL" -i "$here/openssl.patch"

echo "building OpenSSL $OPENSSL"
cd "$work/openssl-$OPENSSL"
# Only what TLS 1.3 for QUIC needs. No config file is read: on macOS /etc/ssl's belongs to another library.
# The prefix ends up in the library as where to look for modules, so it is one that does not exist.
quietly ./Configure --prefix=/nonexistent --libdir=lib --openssldir=/etc/ssl no-shared no-tests no-apps no-docs \
    no-module no-legacy no-engine no-dso no-autoload-config no-comp no-ssl3 no-tls1 no-tls1_1 no-dtls no-quic \
    no-cms no-ct no-ocsp no-srp no-psk no-ts no-gost no-idea no-seed no-camellia no-aria no-bf no-cast no-des \
    no-md4 no-mdc2 no-rc2 no-rc4 no-rmd160 no-whirlpool no-sm2 no-sm3 no-sm4 no-siphash no-slh-dsa no-ml-dsa \
    no-tls1_2 no-dsa no-dh no-ec2m no-ocb no-siv no-cmac no-blake2 no-argon2 no-scrypt no-cmp no-http no-rfc3779 \
    no-srtp no-multiblock no-ui-console
quietly make -j"$jobs" build_libs
quietly make install_dev DESTDIR="$work/dest"
mv "$work/dest/nonexistent" "$work/out"
# The one line in which the headers for Linux's two processors differ. RC4 is not built, so nothing reads it.
[ "$os" = macos ] || sed -i 's/define RC4_INT unsigned char/define RC4_INT unsigned int/' "$work/out/include/openssl/configuration.h"

cd "$here"
# There is one set of headers. Libraries for the other processor that this same file built have to go with it, too.
for note in "$os"/built-*; do
    [ -f "$note" ] && [ "$(cut -d' ' -f2- "$note")" = "$recipe" ] || continue
    diff -r "$os/include" "$work/out/include" >&2 || { echo "the headers for the two processors differ" >&2; exit 1; }
done
rm -rf "$os/built$cpu" "$os/include"
mkdir -p "$os/lib"
cp -R "$work/out/include" "$os/include"
for l in ssl crypto; do cp "$work/out/lib/lib$l.a" "$os/lib/lib$l$cpu.a"; done
echo "$want" > "$os/built$cpu"
