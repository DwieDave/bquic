# bquic

QUIC v1 written in [Blood](https://github.com/anomalyco/blood). It speaks to [iroh](https://github.com/n0-computer/iroh) 1.7.0, and is made to take the place of ngtcp2 in blood-iroh.

**Pre-alpha and unaudited. Don't use it to protect anything.** Nobody has reviewed this code. The handshake is OpenSSL's; packets are sealed by Blood's `std.crypto`, which Blood itself calls unaudited.

There is no release yet, and little is known about its speed: see [Not verified](#not-verified).

## What it is

A `Connection` has no socket and no clock. The program gives it the packets that came and the time, and takes from it the packets that are to go. `Burst` sends and receives them, many with one call to the system. Whoever wants none of that takes `Client` or `Server` from `bquic.live`; that server sends no Retry, so a flood of made-up addresses can take all its places until their handshakes time out.

| Package | Folder | What it does | C |
|---|---|---|---|
| `bquic` | `pkg/bquic` | the connection: handshake, streams, datagrams, ids, paths | none |
| `bquic.wire` | `pkg/bquic/wire` | headers, frames, transport parameters, sealing and opening of packets | none |
| `bquic.recovery` | `pkg/bquic/recovery` | what arrived, what is lost, how much may leave and when. BBR or CUBIC | none |
| `bquic.native` | `pkg/bquic/native` | OpenSSL's TLS 1.3, for the handshake and over byte streams, one AES block for header protection, UDP in bursts | all of it: three files, and OpenSSL 3.5.10 |
| `bquic.live` | `pkg/bquic/live` | a client and a server with a socket, a poller and a clock, for programs that have none of their own | none |
| `bquic.speed` | `pkg/bquic/speed` | a program that times key presses beside a stream | none |

[`CONTRACT.md`](pkg/bquic/CONTRACT.md) says how they fit together. It also lists what is not there yet.

**There today:** RFC 9000, 9001 and 9002, with Retry, version negotiation, key updates and moving to another address; datagrams (RFC 9221); certificates, and raw public keys instead of them (RFC 7250), which is what iroh uses; TLS over any byte stream, which blood-iroh's https relay needs; stateless resets; 0-RTT; several paths in one connection, as iroh speaks draft-ietf-quic-multipath; iroh's address discovery and NAT traversal; marks of congestion (ECN), sent and counted; the search for the longest packet a path takes (RFC 8899); CUBIC (RFC 9438) with HyStart++ (RFC 9406) and BBRv3 (draft-ietf-ccwg-bbr).

**Not there:** sharing one connection's load between equal paths.

BBR differs from its draft in seven places. Six are marked "Not in the draft" in [`bbr.blood`](pkg/bquic/recovery/bbr.blood). The seventh is what a mark of congestion (ECN CE) does, which the draft leaves open: here it counts as a loss.

BBR does not share a line evenly with CUBIC. In our simulation it takes most of it where the queue is short, and about half where the queue is deep. A CUBIC that joins a BBR on a line of 100 Mbit/s got at least 40 % in 400 simulated runs with a queue of 200 ms, and at least 18 % in 400 runs with one of 20 ms. Two CUBICs left each other at least 35 % there, in 40 runs. When a path becomes longer, BBR notices it after up to ten seconds, as in the draft, and is slow until then: over 100 ms instead of 20, with 1 % of the packets lost, it carried about a tenth of 100 Mbit/s in our simulation, and most of it afterwards.

## Building

Needs Blood 0.0.23 and a C compiler. The OpenSSL libraries for macOS on Apple silicon and Linux on x86-64 are in the repository. For Linux on arm64 run `pkg/bquic/native/native.sh` once. Then:

```
blood check
blood test
```

The tests against iroh need blood-iroh's test program and pass without having tested anything when it is not named; with `--show-output` they say `SKIPPED`:

```
IROH_INTEROP=…/blood-iroh/pkg/iroh/interop/target/release/iroh-interop blood test
```

It has to be built from the commit that `PEER_COMMIT` in `.github/workflows/ci.yml` names, or a later one. With an older one the tests fail that need what it does not have yet.

## What is proved, and how

All of it on one Mac with Apple silicon. All tests, those with iroh too, also passed on Linux on arm64, in a container on that Mac.

| What | By |
|---|---|
| Packets are those of the standard | the examples of RFC 9001, appendix A, to the byte, and those of RFC 9000 for its numbers |
| Bytes from the network fail and never trap | generated input for headers, frames, transport parameters and acknowledgements. `blood test` runs eight cases of each. Also whole connections that get nonsense, on several paths and in 0-RTT; and damaged handshakes, tickets, certificates and TLS streams, which OpenSSL reads |
| Streams, datagrams, Retry, key updates and several paths work, over lines that lose, repeat and mix up packets | two connections in one test program, on a line and a clock that are made up |
| Loss detection, BBR and CUBIC | a simulated line with a delay, a speed, a queue and losses. Also two connections on one line, and a path that becomes longer |
| Address discovery and NAT traversal | two connections in one test program again, behind simulated routers, with no loss and with 20 %. Both with iroh too, see the next row |
| It speaks with iroh 1.7.0 | `interop_tests.blood`, over UDP on 127.0.0.1: a handshake and an echo, with either side calling, and a connection that goes on over twelve more paths, one after another, while keys change. Five runs of five passed at commit `9e84760`. NAT traversal, ten runs of ten: we start behind a socket that passes packets on, find the way to iroh without it and go on there; and iroh, which was told one address of ours, opens a path to the other. 0-RTT with a ticket of its server, five of five, and from iroh to us, taken and refused. iroh tells us the address it sees us at, and confirms our ECN marks |
| It speaks with ngtcp2 1.27.0 | `tools/interop/run.sh`, with blood-iroh's package `quic` around ngtcp2, both ends in one program, on macOS and not in the CI. Either side calls: handshakes with and without Retry, streams over a bad line, long packets, datagrams, key updates, closing. Six tests of six. No 0-RTT |
| It can stand in for the package `quic` around ngtcp2 that blood-iroh has | that package's own tests, from blood-iroh v0.2.1, in `pkg/bquic/from_quic` and `pkg/bquic/live`. What still differs is in [`CONTRACT.md`](pkg/bquic/CONTRACT.md) |
| It carries a stream and key presses together, with bquic at both ends and with iroh at either | `bquic.speed` through blood-iroh's `line.c`, which delays packets between two programs on one Mac. One run of each, so it says that it works and not how well |

## Not verified

- **Linux on x86-64:** nothing here has been built or run on it. The [CI](.github/workflows/ci.yml) is written to do that and has not run yet.
- **Speed:** measured on one Mac only: from memory to memory, one stream without sockets, against blood-iroh's binding of ngtcp2 (`tools/interop/run.sh … speed`), and over UDP on loopback through `line.c`, against iroh 1.7.0 and that binding. The numbers are not here yet, because nobody but us has read the program that measures. Nothing was measured over a real network. The numbers in the tests come from a simulation.
- **Certificates of the system:** when no roots are given, the system's are taken. That they refuse a certificate of ours is tested, that they take a real server's is not.
- **Real networks:** every packet so far stayed on one machine. No real router and no real relay was in between.
- **Other peers:** it has met iroh 1.7.0, ngtcp2 (`tools/interop`) and itself, no other QUIC implementation.
- **Congestion marks** (ECN): `bquic.recovery` has the rules, tested by themselves, between two sockets on one machine each packet kept its mark, and iroh counted ours rightly. No router has set one.
- **The C** was run under the address and the undefined behaviour sanitizer with all these tests (`blood test --asan`, `--ubsan`, as in the CI), on macOS and on Linux on arm64. The OpenSSL in it was not built for them, so only what bquic's own C does is watched in full. **The script** that builds OpenSSL has run in this repository's form on Linux on arm64 only. The libraries in the repository are blood-iroh's, to the byte.

## Licence

[MIT](LICENSE). [`THIRD-PARTY.md`](THIRD-PARTY.md) names what comes from others:

- OpenSSL 3.5.10, Apache-2.0, as built libraries with a patch of one line. A program that links them has to carry [its licence](pkg/bquic/native/LICENSE.openssl).
- UDP in bursts, from Blood's package `quic`, MIT.

The rest is written from the RFCs and drafts. No code of another QUIC implementation is in it.

This is not iroh and not from its authors: number zero (N0, INC.) has nothing to do with it. "iroh" names the protocol it speaks.
