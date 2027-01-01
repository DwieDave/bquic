#!/bin/sh
# Builds OpenSSL for Android on arm64 into ./linux/lib, beside the Linux libraries, from the source that native.sh pins.
# Apart from native.sh, so that what that one built stays what it describes. Needs clang, llvm-ar, make, patch, perl,
# curl and tar, and ANDROID_SYSROOT: the sysroot of an NDK, of any host.
set -eu
cd "$(dirname "$0")"
here=$PWD
: "${ANDROID_SYSROOT:?the sysroot of an NDK}"
OPENSSL=$(sed -n 's/^OPENSSL=//p' native.sh)
SHA256=$(sed -n 's/^OPENSSL_SHA256=//p' native.sh)
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
curl -fsSL "https://github.com/openssl/openssl/releases/download/openssl-$OPENSSL/openssl-$OPENSSL.tar.gz" -o "$work/o.tar.gz"
echo "$SHA256  $work/o.tar.gz" | sha256sum -c - >/dev/null
tar -xf "$work/o.tar.gz" -C "$work"
patch -p1 -F0 -d "$work/openssl-$OPENSSL" -i "$here/openssl.patch" >/dev/null
cd "$work/openssl-$OPENSSL"
export SOURCE_DATE_EPOCH=1796083200 ZERO_AR_DATE=1
# The same choice of parts as in native.sh.
options=$(sed -n '/Configure \$target/,/no-srtp/p' "$here/native.sh" | tr -d '\\' | sed 's/.*--openssldir=\/etc\/ssl//; s/^quietly .*\$target//')
CC="clang --target=aarch64-linux-android26 --sysroot=$ANDROID_SYSROOT" AR=llvm-ar RANLIB=llvm-ranlib \
    ./Configure linux-aarch64 --prefix=/nonexistent --libdir=lib --openssldir=/etc/ssl $options > "$work/log" 2>&1 || { tail -40 "$work/log" >&2; exit 1; }
make -j"$(nproc)" build_libs > "$work/log" 2>&1 || { tail -40 "$work/log" >&2; exit 1; }
for l in ssl crypto; do cp "lib$l.a" "$here/linux/lib/lib$l-android-arm64.a"; done
