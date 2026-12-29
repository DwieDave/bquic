#!/bin/sh
# Compares with noq 1.7.0, the QUIC of iroh 1.7.0, whom bquic lets in by certificates and lists of revoked ones, over UDP on
# 127.0.0.1. Needs Rust. iroh's own endpoints have keys and no certificates, so its program cannot show this.
set -eu
cd "$(dirname "$0")/../../.."
work=${TMPDIR:-/tmp}/bquic-and-noq
rm -rf "$work/files"
mkdir -p "$work/files"
blood build noq_end.main -o "$work/noq_end"
CARGO_TARGET_DIR="$work/target" cargo run -q --locked --manifest-path tools/interop/noq/Cargo.toml -- "$work/noq_end" "$work/files"
