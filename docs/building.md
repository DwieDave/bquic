# Building and testing

| Package | Folder | What it does | C |
|---|---|---|---|
| `bquic` | `pkg/bquic` | the connection: handshake, streams, datagrams, ids, paths | none |
| `bquic.wire` | `pkg/bquic/wire` | headers, frames, transport parameters, sealing and opening of packets | none |
| `bquic.recovery` | `pkg/bquic/recovery` | what arrived, what is lost, how much may leave and when. BBR or CUBIC | none |
| `bquic.native` | `pkg/bquic/native` | OpenSSL's TLS 1.3, for the handshake and over byte streams, one AES block for header protection, UDP in bursts | all of it: three files, and OpenSSL 3.5.10 |
| `bquic.live` | `pkg/bquic/live` | a client and a server with a socket, a poller and a clock, for programs that have none of their own | none |
| `bquic.speed` | `pkg/bquic/speed` | a program that times key presses beside a stream | none |

## The C libraries

OpenSSL for macOS on Apple silicon and for Linux on x86-64 is in the repository, see [`native`](../pkg/bquic/native/README.md). **For Linux on arm64 it is not:** there a program that depends on bquic fails when it is linked, because the linker finds the library for x86-64. Libraries for arm64 are to come with a later version. Until then they have to be built, and not in the fetched package: Blood puts a fetched package back to what its tag holds, so what is built there does not last. Fork this repository, run `pkg/bquic/native/native.sh` there on Linux on arm64, commit `pkg/bquic/native/linux`, and name your fork in `package.blood`; or keep a clone inside your own workspace.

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

`tools/interop/run.sh` tests bquic against ngtcp2, on macOS.
