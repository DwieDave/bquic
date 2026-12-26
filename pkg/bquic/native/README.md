# bquic.native

All of bquic's C. `mask.c` is one block of AES for header protection, which Blood's `std.crypto` does not give out. `tls.c` is OpenSSL's TLS 1.3: the handshake without records, for QUIC, and whole TLS over a byte stream that the caller moves. `udp.c` sends and receives UDP in bursts; it comes from Blood's package `quic` ([`LICENSE.quic`](LICENSE.quic)). The rest is OpenSSL, for TLS alone.

`macos` (Apple silicon, macOS 15 and later) and `linux` (x86-64 and arm64, side by side) hold OpenSSL 3.5.10 as static libraries with their headers, built by `native.sh` with [`openssl.patch`](openssl.patch): one line that names the Apple M5, as OpenSSL's own commit `9b810d9256` did for 4.0 and later. On macOS OpenSSL takes its fastest AES-GCM only on processors it knows by name.

```
a80c3159e1388c56a844dad120701d49ebf4e53b5ea0336b502897f31591e79f  macos/lib/libcrypto.a
082bc844a67f6f08694efa70a4705910aef5891e690d3e762581e377dabb7478  macos/lib/libssl.a
885f1bb997408bd5e549534e1de079f083289a34f41050b7fd055248225bce95  linux/lib/libcrypto-x86_64.a
a7b8ae5c32254678708f19c29e1e26ea297770c607da57a596f7b074e6e5a751  linux/lib/libssl-x86_64.a
25c34d6f0806d5bcaa910f541ace4e50a3b6417c5ebdaf6ffebdbe4add6ae51e  linux/lib/libcrypto-arm64.a
d95ecbae36f4016d804098453ae5f9771aeb302457736d4549c164a7b4c24678  linux/lib/libssl-arm64.a
```

Blood's manifest cannot name a library for one processor only, so `tls.c` asks for the two of its own. The headers for Linux are one set. For arm64 OpenSSL makes one line of them differently, the type `RC4_INT` in `configuration.h`; here it is x86-64's for both, as RC4 is not built. `native.sh` and the CI fail if another line differs.

Those for macOS and for Linux on x86-64 are the files of biroh at commit `8ca56a9`, to the byte. They were all built with:

- **macOS:** macOS 26.7.3 with the Command Line Tools 27.0, Apple clang 21.0.0 (clang-2100.3.34.2), macOS SDK 27.0. Other tools give other bytes.
- **Linux, x86-64:** in GitHub's CI, in a container of Ubuntu 22.04 (glibc 2.35), gcc 11.4.0-1ubuntu1~22.04.5, binutils 2.38-4ubuntu2.14.
- **Linux, arm64:** in a container of Ubuntu 22.04 on a Mac with Apple silicon, with the same versions of glibc, gcc and binutils. GitHub's CI had built the same bytes before, on its own machines.

The CI of this repository builds those for Linux twice in every run and compares them with each other and with these.

`native.sh` downloads OpenSSL's released source, compares it with the SHA-256 written in it and holds all flags. The script is that repository's without the other library it builds there, and with the libraries for Linux's two processors side by side. The notes named `built` hold the processor and a checksum of the script and the patch.

A program that links these contains OpenSSL (Apache-2.0) and has to carry [`LICENSE.openssl`](LICENSE.openssl).
