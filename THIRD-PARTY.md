# What comes from others

Everything in this repository is under the MIT license in [`LICENSE`](LICENSE), except what this file names.

The source is written from the RFCs and drafts of the IETF, except what the tables name. No code of ngtcp2, noq, quinn or another QUIC implementation is in what a program gets by depending on it; one file of tests follows noq's, see the last row of the first table.

## In the source

| What | From | License | Text |
|---|---|---|---|
| `pkg/bquic/native/udp.c`, `pkg/bquic/burst.blood` and its tests: UDP in bursts | the package `quic` of [Blood](https://github.com/anomalyco/blood), Copyright (c) 2026 Anomaly, as changed in biroh | MIT | [`pkg/bquic/native/LICENSE.quic`](pkg/bquic/native/LICENSE.quic) |
| `pkg/bquic/native/tls.c`, in parts: the checks of a raw key and of a pinned root, the server's name, reading a list of roots, where Linux keeps the system's roots, and TLS over a byte stream. Some 30 lines are the same | `quic_shim.c` of biroh's package `quic`, nearly all of it biroh's own addition, Copyright (c) 2026 DwieDave; the rest Blood's, Copyright (c) 2026 Anomaly | MIT | [`LICENSE`](LICENSE), [`pkg/bquic/native/LICENSE.quic`](pkg/bquic/native/LICENSE.quic) |
| Tests that show bquic can stand in for that package: `pkg/bquic/from_quic`, `pkg/bquic/live/endpoint_tests.blood`, `pkg/bquic/live/policy_tests.blood`, one in `pkg/bquic/parts_tests.blood` | the same package, as in biroh v0.2.1 (1a8c323) | MIT | the same |
| The 20 sequences in `pkg/bquic/noq_random_tests.blood`, step by step, and what kinds of steps there are | noq-proto 1.7.0, `src/tests/proptests.rs` and `src/tests/random_interaction.rs`, Copyright (c) 2018-2025 The quinn Developers, Copyright (c) 2025 N0, Inc. | MIT or Apache-2.0, used under MIT | [`pkg/bquic/LICENSE.noq`](pkg/bquic/LICENSE.noq) |

## Numbers and formulas

| What | From |
|---|---|
| Constants, tables, test vectors and algorithms of QUIC, its recovery, CUBIC, HyStart++ and BBR | the RFCs and drafts that the source names where it uses them |
| Numbers of frames and transport parameters, the order of their fields and which values are refused, for multipath, address discovery and NAT traversal; for NAT traversal also 9 questions for each address and round, the first pause of a tenth of the initial round trip and 2 seconds as the longest | noq-proto 1.7.0, the QUIC of [iroh](https://github.com/n0-computer/iroh), MIT or Apache-2.0. Read for what it does and which numbers it uses; no code was copied. Six numbers of `recovery` are the same as there: 64 ranges in an ACK, 3 losses until a path counts as too narrow, 60 seconds until long packets are tried on it again, 20 bytes as the end of the search, and 2 and 10 ms as the least and the most that the pacer makes up for after a late wake |
| The situations that `pkg/bquic/noq_*_tests.blood` try, except the sequences named above, and some in the other tests that name noq | noq-proto 1.7.0, `src/tests` and the tests beside its code, MIT or Apache-2.0. Written anew; no code was copied |
| The names and the order of the frame counters in `FrameStats` | noq-proto 1.7.0, `FrameStats`, MIT or Apache-2.0, so that whoever knows them there finds them here |
| In a qlog, the names of frames and parameters that the drafts do not know (`pkg/bquic/qlog.blood`) | iroh 1.7.0 and noq-proto 1.7.0, MIT or Apache-2.0, so that one viewer reads both logs |
| 2 seconds as the longest wait between two timeouts, 1 where a silence of 25 seconds or less ends the connection, one and a half round trips on a slow line; 65,536 callers, 10 MiB for each and 100 MiB for all; 15 seconds and two weeks for tokens, two of them for each client; 60 seconds as the most that three timeouts count for | noq-proto 1.7.0, MIT or Apache-2.0; numbers only |
| What a peer is asked to do about its ACKs unless the application says otherwise (one after the second packet, and for a gap of two), 25 ms as the longest delay asked for on a short round trip, and that a fifth of difference is worth asking again | noq-proto 1.7.0, MIT or Apache-2.0; numbers only |
| An ACK after ten packets | what biroh sets on ngtcp2 |
| An ACK after an eighth of the round trip at the latest | ngtcp2 1.27.0, as measured from outside |

## In the built libraries, `pkg/bquic/native`

| What | Version | License | Text |
|---|---|---|---|
| `libssl*.a`, `libcrypto*.a`, `include/openssl`: [OpenSSL](https://www.openssl.org), Copyright The OpenSSL Project Authors | 3.5.10, patched | Apache-2.0 | [`pkg/bquic/native/LICENSE.openssl`](pkg/bquic/native/LICENSE.openssl) |

[`pkg/bquic/native/native.sh`](pkg/bquic/native/native.sh) builds them from the released source, which it checks against the SHA-256 written in it. It is changed in one line by [`openssl.patch`](pkg/bquic/native/openssl.patch), which is OpenSSL's own later commit `9b810d9256`: it adds the Apple M5 to the processors whose fastest code is used.

OpenSSL is a trademark of the OpenSSL Software Foundation, which has nothing to do with this repository and does not endorse it.
