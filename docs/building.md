# Building and testing

| Package | Folder | What it does | C |
|---|---|---|---|
| `bquic` | `pkg/bquic` | the connection: handshake, streams, datagrams, ids, paths | none |
| `bquic.wire` | `pkg/bquic/wire` | headers, frames, transport parameters, sealing and opening of packets | none |
| `bquic.recovery` | `pkg/bquic/recovery` | what arrived, what is lost, how much may leave and when. BBR or CUBIC | none |
| `bquic.native` | `pkg/bquic/native` | OpenSSL's TLS 1.3, for the handshake and over byte streams, one AES block for header protection, UDP in bursts | all of it: three files, and OpenSSL 3.5.10 |
| `bquic.live` | `pkg/bquic/live` | a client and a server with a socket, a poller and a clock, for programs that have none of their own | none |
| `ios` | `examples/ios` | a library for an iPhone, and a program that calls it | `main.c`, which stands for the app |
| `bquic.speed` | `pkg/bquic/speed` | a program that times key presses beside a stream | none |

## The C libraries

OpenSSL for macOS on Apple silicon, for Linux on x86-64 and arm64, and for the iPhone and its simulator is in the repository, see [`native`](../pkg/bquic/native/README.md). Nothing has to be built first. In 0.1.0 the libraries for arm64 were missing, and a program that depends on it does not link there.

## iOS

From iOS 17.4, on arm64. `blood build PACKAGE --emit staticlib --target ios-arm64` (or `ios-sim-arm64`) makes an archive of your package with bquic in it. Link it with the two libraries of OpenSSL in `pkg/bquic/native/ios/lib` (or `ios-sim/lib`). [`examples/ios`](../examples/ios/run.sh) is a whole example. With the identifier of a simulator that is running it starts there; without one it only builds, for the iPhone too:

```
examples/ios/run.sh UDID
```

What is different on iOS:

- **Name your roots.** There is no folder with the system's certificates that OpenSSL could read, so without `ca_pem` no certificate is trusted. Keys without certificates need none.
- Packets are sent and read one by one, without marks of congestion (ECN), and `Burst.local` gives the `here` that you pass.

## Tests

```
blood check
blood test
```

The tests against iroh need the test program of [biroh](https://github.com/DwieDave/biroh), in Rust. Without it they pass without having tested anything; with `--show-output` they say `SKIPPED`.

```
IROH_INTEROP=…/biroh/pkg/iroh/interop/target/release/iroh-interop blood test
```

Build it from the commit that `PEER_COMMIT` in [`ci.yml`](../.github/workflows/ci.yml) names, or a later one.

`tools/interop/run.sh` tests bquic against ngtcp2, on macOS. `tools/interop/noq/run.sh` compares whom bquic and noq let in by certificates and by lists of those that were taken back. It needs Rust and is not in the CI.
