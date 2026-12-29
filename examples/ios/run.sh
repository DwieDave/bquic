#!/bin/sh
# Builds this example for iOS and runs it in a simulator that is booted: examples/ios/run.sh UDID
# Without UDID it only builds, for the phone as well. xcrun simctl list shows the simulators.
set -eu
cd "$(dirname "$0")/../.."
native=pkg/bquic/native
work=${TMPDIR:-/tmp}/bquic-on-ios
rm -rf "$work"
mkdir -p "$work"
export BLOOD_IOS_SDK=$(xcrun --sdk iphoneos --show-sdk-path)
export BLOOD_IOS_SIMULATOR_SDK=$(xcrun --sdk iphonesimulator --show-sdk-path)

# Blood's archive has bquic and its C, but not OpenSSL: whoever links the app names the two libraries.
build() { # Blood's target, clang's, SDK, folder of the libraries
    blood build ios --emit staticlib --emit-header "$work/ios.h" --target "$1" -o "$work/$1.a"
    clang -std=c11 -Wall -Wextra -O2 -target "$2" -isysroot "$3" -I "$work" examples/ios/main.c "$work/$1.a" "$4/libssl.a" "$4/libcrypto.a" -o "$work/$1"
}
build ios-arm64 arm64-apple-ios17.4 "$BLOOD_IOS_SDK" "$native/ios/lib"

# What the whole program asks the system for has to be in the SDK's headers, see README.md in pkg/bquic/native for what this misses.
# The compiler puts in the names of the first pattern itself.
export LC_ALL=C
nm -u "$work/ios-arm64" | sed 's/^ *//; s/^_//' | grep -vxE '__stack_chk_(fail|guard)|__chkstk_darwin|_tlv_bootstrap|dyld_stub_binder|bzero|__[a-z]+_chk' | sort -u > "$work/wants"
[ -s "$work/wants" ] || { echo "no symbols found to check" >&2; exit 1; }
grep -rhoE '[A-Za-z_][A-Za-z0-9_]*' "$BLOOD_IOS_SDK/usr/include" | sort -u > "$work/public"
comm -23 "$work/wants" "$work/public" > "$work/hidden"
[ ! -s "$work/hidden" ] || { echo "in no header of the system:" >&2; cat "$work/hidden" >&2; exit 1; }

build ios-sim-arm64 arm64-apple-ios17.4-simulator "$BLOOD_IOS_SIMULATOR_SDK" "$native/ios-sim/lib"
[ $# -ge 1 ] || exit 0

cd "$work"
printf 'subjectAltName=DNS:localhost\nbasicConstraints=CA:FALSE\n' > leaf.cnf
for root in root other; do
    openssl req -x509 -newkey rsa:2048 -nodes -keyout $root.key -out $root.pem -days 2 -subj "/CN=$root" 2> /dev/null
done
openssl req -newkey rsa:2048 -nodes -keyout key.pem -out leaf.csr -subj /CN=localhost 2> /dev/null
openssl x509 -req -in leaf.csr -CA root.pem -CAkey root.key -CAcreateserial -days 2 -extfile leaf.cnf -out cert.pem 2> /dev/null
xcrun simctl spawn "$1" "$work/ios-sim-arm64" "$work/cert.pem" "$work/key.pem" "$work/root.pem" "$work/other.pem"
