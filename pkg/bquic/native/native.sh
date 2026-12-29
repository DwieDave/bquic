#!/bin/sh
# Builds the C libraries bquic links, static, from OpenSSL's pinned source into ./macos or ./linux. On a Mac with Xcode,
# `native.sh ios` builds those for an iPhone into ./ios and `native.sh ios-sim` those for its simulator into ./ios-sim.
# What it builds is in the repository. ./linux holds the libraries for x86-64 and for arm64 side by side; a run replaces
# those of the processor it runs on. It does nothing when they are already what this file describes.
# OpenSSL is built with openssl.patch, see README.md.
# Needs a C compiler, make, patch, perl, curl and tar: on macOS that is Xcode's command line tools.
# OPENSSL_SOURCE may name the source as a file that is already here. It is checked like one that is fetched.
set -eu
cd "$(dirname "$0")"
here=$PWD

OPENSSL=3.5.10
OPENSSL_SHA256=809c73022dfbda5dc7c6c6908cb838d59cbbace61c02f4e6b5cbf0b3c456ca03
# Before 3.3.1 SSL_free_buffers could free what was still in use (CVE-2024-4741).
[ "$(printf '%s\n' 3.3.1 "$OPENSSL" | sort -V | head -1)" = 3.3.1 ] || { echo "OpenSSL $OPENSSL is older than 3.3.1" >&2; exit 1; }

# Blood's manifest tells macOS from Linux but not one processor from another, so on Linux the names do, see tls.c.
# Libraries for iPhones and for the simulator are both arm64 and cannot be told apart by a name in one archive, so each has a folder.
# $os has the notes, whose names end in $note, and $libs the libraries, whose names end in $cpu.
target=
case "$(uname -s) $(uname -m) ${1:-}" in
    "Darwin arm64 ios") os=ios cpu= note=-device libs=ios/lib target="ios64-xcrun -mios-version-min=17.4" sdk=iphoneos ;;
    "Darwin arm64 ios-sim") os=ios cpu= note=-sim libs=ios-sim/lib target="iossimulator-arm64-xcrun -mios-simulator-version-min=17.4" sdk=iphonesimulator ;;
    "Darwin "*" ") os=macos cpu= note= libs=macos/lib ;;
    "Linux x86_64 ") os=linux cpu=-x86_64 note=-x86_64 libs=linux/lib ;;
    "Linux aarch64 ") os=linux cpu=-arm64 note=-arm64 libs=linux/lib ;;
    *) echo "only for macOS, for Linux on x86-64 and arm64, and on a Mac with Apple silicon for ios and ios-sim" >&2; exit 1 ;;
esac
recipe=$(cat native.sh openssl.patch | cksum)
want="$(uname -m) $recipe"
[ "$(cat "$os/built$note" 2>/dev/null)" = "$want" ] && exit 0

work=$(mktemp -d "${TMPDIR:-/tmp}/bquic-native.XXXXXX")
trap 'rm -rf "$work"' EXIT
jobs=$(getconf _NPROCESSORS_ONLN)
# The oldest macOS Blood builds for.
[ "$os" = ios ] || export MACOSX_DEPLOYMENT_TARGET=15.0
# No date of the build in the libraries: 2026-12-01, OpenSSL $OPENSSL's own.
export SOURCE_DATE_EPOCH=1796083200 ZERO_AR_DATE=1

fetch() { # url, sha256, file
    if [ -n "${OPENSSL_SOURCE:-}" ]; then cp "$OPENSSL_SOURCE" "$work/$3"; else
        echo "fetching $1"
        curl -fsSL "$1" -o "$work/$3"
    fi
    if command -v sha256sum >/dev/null; then sum=$(sha256sum "$work/$3"); else sum=$(shasum -a 256 "$work/$3"); fi
    [ "${sum%% *}" = "$2" ] || { echo "$1: sha256 is ${sum%% *}, not $2" >&2; exit 1; }
    tar -xf "$work/$3" -C "$work"
}
quietly() { "$@" > "$work/log" 2>&1 || { tail -40 "$work/log" >&2; exit 1; }; }

fetch "https://github.com/openssl/openssl/releases/download/openssl-$OPENSSL/openssl-$OPENSSL.tar.gz" "$OPENSSL_SHA256" openssl.tar.gz
# Every line around a change has to be as expected.
quietly patch -p1 -F0 -d "$work/openssl-$OPENSSL" -i "$here/openssl.patch"

echo "building OpenSSL $OPENSSL for $os$note"
cd "$work/openssl-$OPENSSL"
# Only what TLS 1.3 for QUIC needs. No config file is read: on macOS /etc/ssl's belongs to another library.
# The prefix ends up in the library as where to look for modules, so it is one that does not exist.
# $target is empty, or a target and its flag.
quietly ./Configure $target --prefix=/nonexistent --libdir=lib --openssldir=/etc/ssl no-shared no-tests no-apps no-docs \
    no-module no-legacy no-engine no-dso no-autoload-config no-comp no-ssl3 no-tls1 no-tls1_1 no-dtls no-quic \
    no-cms no-ct no-ocsp no-srp no-psk no-ts no-gost no-idea no-seed no-camellia no-aria no-bf no-cast no-des \
    no-md4 no-mdc2 no-rc2 no-rc4 no-rmd160 no-whirlpool no-sm2 no-sm3 no-sm4 no-siphash no-slh-dsa no-ml-dsa \
    no-tls1_2 no-dsa no-dh no-ec2m no-ocb no-siv no-cmac no-blake2 no-argon2 no-scrypt no-cmp no-http no-rfc3779 \
    no-srtp no-multiblock no-ui-console
quietly make -j"$jobs" build_libs
quietly make install_dev DESTDIR="$work/dest"
mv "$work/dest/nonexistent" "$work/out"
# There is one set of headers for all. In this file OpenSSL names the system, leaves out what iOS lacks, and sets a type of RC4, which
# is not built. No other header reads any of it, and neither does bquic.
perl -0pi -e 's/^# ifndef (OPENSSL_SYS_\w+|OPENSSL_NO_ASYNC)\n#  define \1( 1)?\n# endif\n//mg; s/define RC4_INT unsigned char/define RC4_INT unsigned int/' \
    "$work/out/include/openssl/configuration.h"
# Apple refuses apps that use what it does not document: whatever these libraries want from the system has to be in its headers.
# The compiler puts in the rest itself.
if [ "$os" = ios ]; then
    export LC_ALL=C
    headers=$(xcrun --sdk "$sdk" --show-sdk-path)/usr/include
    nm -gU "$work/out/lib/"*.a | awk 'NF == 3 { print $3 }' | sort -u > "$work/has"
    nm -gu "$work/out/lib/"*.a | awk 'NF == 1 && /^_/ || NF == 2 && $1 == "U" { print $NF }' | sort -u > "$work/wants"
    comm -13 "$work/has" "$work/wants" | sed 's/^_//' | grep -vxE '__stack_chk_(fail|guard)|__chkstk_darwin|_tlv_bootstrap|bzero|__[a-z]+_chk' > "$work/system"
    [ -s "$work/system" ] || { echo "no symbols found to check" >&2; exit 1; }
    grep -rhoE '[A-Za-z_][A-Za-z0-9_]*' "$headers" | sort -u > "$work/public"
    sort -u "$work/system" | comm -23 - "$work/public" > "$work/hidden"
    [ ! -s "$work/hidden" ] || { echo "in no header of the system:" >&2; cat "$work/hidden" >&2; exit 1; }
fi

cd "$here"
# Libraries for other systems that this same file built have to go with these headers, too.
for other in */built*; do
    [ -f "$other" ] && [ "$(cut -d' ' -f2- "$other")" = "$recipe" ] || continue
    diff -r include "$work/out/include" >&2 || { echo "these headers are not those of $other" >&2; exit 1; }
done
rm -rf "$os/built$note" include
mkdir -p "$os" "$libs"
cp -R "$work/out/include" include
for l in ssl crypto; do cp "$work/out/lib/lib$l.a" "$libs/lib$l$cpu.a"; done
echo "$want" > "$os/built$note"
