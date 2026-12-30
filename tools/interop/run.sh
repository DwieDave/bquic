#!/bin/sh
# Tests bquic against ngtcp2, or times both: tools/interop/run.sh QUIC [speed [ours|theirs [LENGTH]]]
# QUIC is the folder of biroh's package `quic`, which wraps ngtcp2 and has nearly the same functions. It is not
# published on its own, so nothing in the workspace may depend on it. This puts one together that does, and removes it.
set -eu
[ $# -ge 1 ] || { sed -n '2,4p' "$0" >&2; exit 2; }
quic=$(cd "$1" && pwd)
here=$(cd "$(dirname "$0")" && pwd)
work=$(mktemp -d)
# A cache of its own: a fetch with a lock this short may take packages of other projects out of the shared one.
export BLOOD_CACHE_DIR=$(mktemp -d)
trap 'rm -rf "$work" "$BLOOD_CACHE_DIR"' EXIT
mkdir "$work/pkg"
cp -R "$here/../../pkg/bquic" "$work/pkg/bquic"
cp -R "$here/mixed" "$work/pkg/mixed"
cp -R "$quic" "$work/pkg/quic"
cp "$here/package.lock" "$work/package.lock"
cat > "$work/workspace.blood" <<'END'
Workspace {
    toolchain: "0.0.27"
    members: ["pkg/bquic", "pkg/bquic/native", "pkg/bquic/wire", "pkg/bquic/recovery", "pkg/quic", "pkg/mixed"]
}
END
cd "$work"
blood pkg fetch
if [ "${2:-}" != speed ]; then
    blood test pkg/mixed
    exit
fi
# ngtcp2's end takes OpenSSL's order, AES-256 first. Ours has to do the same, or the ciphers are compared.
c=pkg/bquic/native/tls.c
sed 's/TLS_AES_128_GCM_SHA256:TLS_AES_256_GCM_SHA384/TLS_AES_256_GCM_SHA384:TLS_AES_128_GCM_SHA256/' "$c" > tls.c
if cmp -s tls.c "$c"; then echo "the ciphers in $c are not where they were" >&2; exit 1; fi
mv tls.c "$c"
blood build mixed.speed.main -o speed
shift 2
./speed "$@"
