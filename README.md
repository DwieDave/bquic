# bquic

QUIC v1 in [Blood](https://github.com/anomalyco/blood), which also speaks the extensions of [iroh](https://github.com/n0-computer/iroh) 1.7.0.

**Pre-alpha and unaudited: don't protect anything with it.** OpenSSL does the handshake, Blood's own unaudited `std.crypto` seals the packets.
Tested on macOS on Apple silicon and on Linux on x86-64 and arm64.

## Use

Needs Blood 0.0.23 and a C compiler. In `package.blood`, then `blood pkg lock`:

```blood
deps: [
    Dep { name: "bquic", source: .Git { url: "https://github.com/DwieDave/bquic.git", tag: "v0.1.0", path: "pkg/bquic" }, caps: [], allow_ffi: true }
    Dep { name: "bquic.native", source: .Git { url: "https://github.com/DwieDave/bquic.git", tag: "v0.1.0", path: "pkg/bquic/native" }, caps: [], allow_ffi: true }
    Dep { name: "bquic.wire", source: .Git { url: "https://github.com/DwieDave/bquic.git", tag: "v0.1.0", path: "pkg/bquic/wire" }, caps: [], allow_ffi: true }
]
```

[`examples/hello`](examples/hello/main.blood) connects a client and a server in 40 lines. In a clone of this repository:

```
$ blood run hello.main
hello from blood
```

A `Connection` has no socket and no clock: you move the packets. `bquic.live` (`pkg/bquic/live`, caps `[.Clock, .Net]`) has a `Client` and a `Server` that do it for you.

**On Linux on arm64 a program with these lines does not link yet:** the OpenSSL that comes along for Linux is for x86-64. [What to do there](docs/building.md#the-c-libraries).

## What is there

| There | Not there |
|---|---|
| RFC 9000, 9001, 9002: streams, Retry, key updates, migration | QUIC version 2, HTTP/3 |
| Datagrams, 0-RTT, stateless reset, ECN | qlog: later |
| Certificates or raw public keys | Writing keys to a file (`SSLKEYLOGFILE`): on purpose, a program's users did not ask for it |
| BBRv3 and CUBIC, the search for the longest packet | Reno: CUBIC is no slower |
| Several paths, address discovery and NAT traversal, as iroh has them | Sharing the load between equal paths |
| macOS on Apple silicon, Linux | Windows |

What was measured of its speed, and what was not, is in [`docs/status.md`](docs/status.md#not-verified).

More: [what is proved and what is not](docs/status.md), [building and testing](docs/building.md), [names and shapes](pkg/bquic/CONTRACT.md).

## Licence

[MIT](LICENSE). Whoever ships a program with bquic ships OpenSSL, too, and has to carry [its licence](pkg/bquic/native/LICENSE.openssl). [`THIRD-PARTY.md`](THIRD-PARTY.md) names everything that comes from others.
The private keys in the tests are throwaway keys, used on 127.0.0.1 only.

Not from the authors of iroh: number zero (N0, INC.) has nothing to do with it.
