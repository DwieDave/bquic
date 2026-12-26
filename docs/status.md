# What is proved, and what is not

At 0.1.1.

## Proved

All of it on one Mac with Apple silicon. All tests, those with iroh too, also passed in the [CI](../.github/workflows/ci.yml) on Linux on x86-64 and on arm64.

| What | By |
|---|---|
| Packets are those of the standard | the examples of RFC 9001, appendix A, to the byte, and those of RFC 9000 for its numbers |
| Bytes from the network fail and never trap | generated input for headers, frames, transport parameters and acknowledgements. `blood test` runs eight cases of each. Also whole connections that get nonsense, on several paths and in 0-RTT; and damaged handshakes, tickets, certificates and TLS streams, which OpenSSL reads |
| Streams, datagrams, Retry, key updates and several paths work, over lines that lose, repeat and mix up packets | two connections in one test program, on a line and a clock that are made up |
| Loss detection, BBR and CUBIC | a simulated line with a delay, a speed, a queue and losses. Also two connections on one line, and a path that becomes longer |
| What noq 1.7.0 asks of itself | its 225 tests, read one by one: each is shown by one of ours, or what it asks for is listed under "Missing beside noq". Also up to 60 steps by chance on several paths (open, close, lose, move, change keys, say goodbye), 300 runs each time and 5,000 once |
| Address discovery and NAT traversal | two connections in one test program again, behind simulated routers, with no loss and with 20 %. Both with iroh too, see the next row |
| It speaks with iroh 1.7.0 | `interop_tests.blood`, over UDP on 127.0.0.1: a handshake and an echo, with either side calling, and a connection that goes on over twelve more paths, one after another, while keys change. Five runs of five passed at commit `9e84760`. NAT traversal, ten runs of ten: we start behind a socket that passes packets on, find the way to iroh without it and go on there; and iroh, which was told one address of ours, opens a path to the other. 0-RTT with a ticket of its server, five of five, and from iroh to us, taken and refused. iroh tells us the address it sees us at, and confirms our ECN marks. It takes packets of the length that we choose, and sends as much as a changing window allows, to the byte |
| It speaks with ngtcp2 1.27.0 | `tools/interop/run.sh`, with biroh's package `quic` around ngtcp2, both ends in one program, on macOS and not in the CI. Either side calls: handshakes with and without Retry, streams over a bad line, long packets, datagrams, key updates, closing. Six tests of six. No 0-RTT |
| It can stand in for the package `quic` around ngtcp2 that biroh has | that package's own tests, from biroh v0.2.1, in `pkg/bquic/from_quic` and `pkg/bquic/live`. What still differs is in [`CONTRACT.md`](../pkg/bquic/CONTRACT.md) |
| It carries a stream and key presses together, with bquic at both ends and with iroh at either | `bquic.speed` through biroh's `line.c`, which delays packets between two programs on one Mac. One run of each, so it says that it works and not how well |

## BBR

BBR differs from its draft in seven places. Six are marked "Not in the draft" in [`bbr.blood`](../pkg/bquic/recovery/bbr.blood). The seventh is what a mark of congestion (ECN CE) does, which the draft leaves open: here it counts as a loss.

BBR does not share a line evenly with CUBIC. In our simulation it takes most of it where the queue is short, and about half where the queue is deep. When a path becomes longer, BBR notices it after up to ten seconds, as in the draft, and is slow until then.

Measured at 0.1.0 on a busy Mac, over UDP on loopback through `line.c`: a stream with BBR was 2.5 to 6.5 % slower than one of iroh 1.7.0 with its own default on six of seven lines. On the seventh, whose queue holds only 20 packets, it was faster. A key pressed beside the stream came back sooner on all seven, by up to 81 % in the median where the queue is long. CUBIC is what a connection uses unless told otherwise.

## Missing beside noq

Found by reading noq's tests.

- A second round of NAT traversal does not ask again on a path that is there already.
- The longest packet is searched for on the main path only.
- How many paths there may be cannot be raised while connected.
- A goodbye gets no answer, so whoever closes waits three timeouts instead of one round trip. It takes no owed ACKs along either.
- What was under way when the line broke is asked for ever more rarely. So it may take as long again as the gap until it goes on, when the application sends nothing new and there is no keep-alive. noq asks every few seconds.
- A client does not look at whether a packet came from an address of the server that it knows. RFC 9000, section 9, says that it must drop those that did not. The packet still has to be sealed with the connection's keys.
- No event says that the peer allows more streams again, and a server cannot refuse a bad Retry token with INVALID_TOKEN.
- An end that only receives never lets go of old ranges in its ACKs, so they stay up to about 160 bytes long on a line with losses.
- The first connection id of a client has no reset token, so a client that forgot the connection cannot end it with a reset.

## Not verified

- **Speed:** measured at 0.1.0, and on one Mac only: from memory to memory, one stream without sockets, against biroh's binding of ngtcp2 (`tools/interop/run.sh … speed`), and over UDP on loopback through `line.c`, against iroh 1.7.0 and that binding. Beside iroh 1.7.0, both with their default, CUBIC, on seven simulated lines and on a busy Mac: of 21 rows, which are the stream, the median and the slowest key press on each line, bquic was ahead in 10, level in 11 and behind in none. Each row is 18 to 30 pairs run at the same moment. Ahead or behind takes a clear sign over the pairs and a median difference of at least 0.5 %; that least difference was added after the first rows, when a stream had been behind by 0.00 %. A quiet Mac is still to be measured. Nothing was measured over a real network. The numbers in the tests come from a simulation.
- **Certificates of the system:** when no roots are given, the system's are taken. That they refuse a certificate of ours is tested, that they take a real server's is not.
- **Real networks:** every packet so far stayed on one machine. No real router and no real relay was in between.
- **Other peers:** it has met iroh 1.7.0, ngtcp2 (`tools/interop`) and itself, no other QUIC implementation.
- **Congestion marks** (ECN): `bquic.recovery` has the rules, tested by themselves, between two sockets on one machine each packet kept its mark, and iroh counted ours rightly. No router has set one.
- **The C** was run under the address and the undefined behaviour sanitizer with all these tests (`blood test --asan`, `--ubsan`, as in the CI), on macOS and on Linux on x86-64 and arm64. The OpenSSL in it was not built for them, so only what bquic's own C does is watched in full.
