# What comes from others

Everything in this repository is under the MIT license in [`LICENSE`](LICENSE), except what this file names.

The source is written from the RFCs and drafts of the IETF. No code of another QUIC implementation is in it.

## In the source

| What | From | License | Text |
|---|---|---|---|
| `pkg/bquic/native/udp.c`, `pkg/bquic/burst.blood` and its tests: UDP in bursts | the package `quic` of [Blood](https://github.com/anomalyco/blood), Copyright (c) 2026 Anomaly, as changed in blood-iroh | MIT | [`pkg/bquic/native/LICENSE.quic`](pkg/bquic/native/LICENSE.quic) |
| Tests that show bquic can stand in for that package: `pkg/bquic/from_quic`, `pkg/bquic/live/endpoint_tests.blood`, `pkg/bquic/live/policy_tests.blood`, one in `pkg/bquic/parts_tests.blood` | the same package, as in blood-iroh v0.2.1 (1a8c323) | MIT | the same |

## In the built libraries, `pkg/bquic/native`

| What | Version | License | Text |
|---|---|---|---|
| `libssl.a`, `libcrypto.a`, `include/openssl`: [OpenSSL](https://www.openssl.org), Copyright The OpenSSL Project Authors | 3.5.10, patched | Apache-2.0 | [`pkg/bquic/native/LICENSE.openssl`](pkg/bquic/native/LICENSE.openssl) |

[`pkg/bquic/native/native.sh`](pkg/bquic/native/native.sh) builds them from the released source, which it checks against the SHA-256 written in it. It is changed in one line by [`openssl.patch`](pkg/bquic/native/openssl.patch), which is OpenSSL's own later commit `9b810d9256`: it adds the Apple M5 to the processors whose fastest code is used.

OpenSSL is a trademark of the OpenSSL Software Foundation, which has nothing to do with this repository and does not endorse it.
