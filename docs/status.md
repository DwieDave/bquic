# What is proved, and what is not

At 0.3.4.

## Proved

All of it on one Mac with Apple silicon. All tests, those with iroh too, also passed in the [CI](../.github/workflows/ci.yml) on Linux on x86-64 and on arm64.

| What | By |
|---|---|
| Packets are those of the standard | the examples of RFC 9001, appendix A, to the byte, and those of RFC 9000 for its numbers |
| Bytes from the network fail and never trap | generated input for headers, frames, transport parameters and acknowledgements. `blood test` runs eight cases of each. Also whole connections that get nonsense, on several paths and in 0-RTT; and damaged handshakes, tickets, certificates and TLS streams, which OpenSSL reads |
| Streams, datagrams, Retry, key updates and several paths work, over lines that lose, repeat and mix up packets | two connections in one test program, on a line and a clock that are made up |
| Loss detection, BBR and CUBIC | a simulated line with a delay, a speed, a queue and losses. Also two connections on one line, and a path that becomes longer or slower |
| What noq 1.7.0 asks of itself | its 225 tests, read one by one: each is shown by one of ours, or what it asks for is listed under "Missing beside noq". Also up to 60 steps by chance on several paths (open, close, lose, move, change keys, say goodbye), 300 runs each time and 5,000 once |
| Address discovery and NAT traversal | two connections in one test program again, behind simulated routers, with no loss and with 20 %. Both with iroh too, see the next row |
| It speaks with iroh 1.7.0 | `interop_tests.blood`, over UDP on 127.0.0.1: a handshake and an echo, with either side calling, and a connection that goes on over twelve more paths, one after another, while keys change. Five runs of five passed at commit `9e84760`. NAT traversal, ten runs of ten: we start behind a socket that passes packets on, find the way to iroh without it and go on there; and iroh, which was told one address of ours, opens a path to the other. 0-RTT with a ticket of its server, five of five, and from iroh to us, taken and refused. iroh tells us the address it sees us at, and confirms our ECN marks. It takes packets of the length that we choose, and sends as much as a changing window allows, to the byte. It waits for a second while our application decides whether to talk to it, with either side calling, and stops at once when the answer is no. Asked for an ACK after 100 packets, it sends 8 to 10 where it sent 80 to 127, four runs of four; that it asks us was not tried |
| Revoked certificates are refused | lists that openssl 4.1.0 made and signed with P-256: the client's certificate or the one above it on a list, a list that has run out, and two signed by another key. Our own tests make theirs too, with Ed25519. Damaged files too, with one list and with several: none of them let in a client that a list in it names, unless the file was cut between two lists and nobody had said how many there are. None from a public authority was tried |
| Of certificates and lists it thinks as noq 1.7.0 does | `tools/interop/noq/run.sh`, over UDP on 127.0.0.1, with chains and lists by `rcgen`: eight sets of lists, each with the four ways to be less strict, for a server that checks a client and a client that checks a server; and clients whose certificate nobody knows, or that show none. In 70 cases of 70 bquic and noq let in the same, noq with `enforce_revocation_expiration`, which is always so with bquic. The alert differs where a list has run out, or where two things are wrong at once. Once on macOS, not in the CI. iroh's endpoints have keys and no certificates, but its relay has one: with a list that does not cover it, our client refuses it, and takes it with `without_list_accepted` |
| Whoever is reached by a goodbye hears it, and nobody says it more than three times unasked | two connections in one test program, on lines that lose and break off, with programs that stop and sockets that refuse: 400 runs by chance in each test run. A client that closes while the server is not at work was tried over UDP on 127.0.0.1 |
| The application's own check | two connections in one test program: yes, no, no answer, an answer too late, over bad lines, after a ticket. A server that waits holds 16 packets of a client that sends without end, and a client that is refused gets no ticket, no token and no address |
| It works in the simulator of an iPhone | [`examples/ios`](../examples/ios/ios.blood) in an iPhone 17 Pro with iOS 27.3, simulated: a handshake with a certificate and 4 MB there and back between two sockets on 127.0.0.1, a root that did not sign it, and a connection with keys alone. `blood test` cannot run there, so the tests themselves did not |
| It speaks with ngtcp2 1.27.0 | `tools/interop/run.sh`, with biroh's package `quic` around ngtcp2, both ends in one program, on macOS and not in the CI. Either side calls: handshakes with and without Retry, streams over a bad line, long packets, datagrams, key updates, closing. Six tests of six. No 0-RTT |
| It can stand in for the package `quic` around ngtcp2 that biroh has | that package's own tests, from biroh v0.2.1, in `pkg/bquic/from_quic` and `pkg/bquic/live`. What still differs is in [`CONTRACT.md`](../pkg/bquic/CONTRACT.md) |
| It carries a stream and key presses together, with bquic at both ends and with iroh at either | `bquic.speed` through biroh's `line.c`, which delays packets between two programs on one Mac. One run of each, so it says that it works and not how well |

## BBR

BBR differs from its draft in ten places. Nine are marked "Not in the draft" in [`bbr.blood`](../pkg/bquic/recovery/bbr.blood). The tenth is what a mark of congestion (ECN CE) does, which the draft leaves open: here it counts as a loss.

BBR does not share a line evenly with CUBIC. In our simulation it takes most of it where the queue is short, and about half where the queue is deep. When a path becomes longer, BBR notices it after up to ten seconds, as in the draft, and is slow until then.

Measured at 0.1.0 on a busy Mac, over UDP on loopback through `line.c`: a stream with BBR was 2.5 to 6.5 % slower than one of iroh 1.7.0 with its own default on six of seven lines. On the seventh, whose queue holds only 20 packets, it was faster. A key pressed beside the stream came back sooner on all seven, by up to 81 % in the median where the queue is long. CUBIC is what a connection uses unless told otherwise.

## On macOS it makes two calls that Apple does not document

`sendmsg_x` and `recvmsg_x` send and read many packets at once. Apple may refuse a program in the Mac App Store that uses them, and may take them away. If they are not there, bquic sends and reads packets one by one. There is no switch yet to build without them. On iOS they are never used.

## Missing beside noq

Found by reading noq's tests and its functions. It waits for a decision:

- A congestion control of the application's own, and a log of the keys, for Wireshark.

## Where it leaves the RFCs

- After a gap in the line a connection asks again every two seconds at the latest. RFC 9002, section 6.2.1, lets that time double without end, and then it can take as long again as the gap until it goes on. noq does the same.
- A client that moves to another address of its own before it went to the one the server prefers asks at one place only. RFC 9000, section 9.6.3, would have it ask at the server's old and its preferred address at once (a SHOULD). It stays connected, and can go to the preferred one with `Connection.migrate`.
- A server that has gone over to its preferred address still takes new packets at the old one. RFC 9000, section 9.6.2, would have it drop them (a SHOULD).

## Tried, and left out

- **A stream that gives its buffer back while it has nothing to send.** A stream keeps its buffer until it is closed, up to 4 MiB in each direction by default. Giving it back with `free` does not lower what macOS counts for the program: twelve buffers of 2 MiB were 26.4 MB before and after, and bquic with one stream had 4.6 MB before and after. The pages stay with the program for its own next buffers. Then bursts that lie further apart than the wait before giving back cost more: 1 MiB every 11 s, given back after 10 s, needed 6.2 and 7.8 MB at the peak and not 4.8 and 5.1, two runs each. On Linux `free` does give it back, 26.5 to 1.4 MB. To keep the buffer and tell the system that its pages are empty (`madvise`) works on both, 26.4 to 1.2 MB on macOS, but takes C and a second call before each new use. Measured on 29 December 2026.
- **A buffer that grows in larger steps.** From 512 KiB on the sender's buffer became four times as large at each step, not twice, and no longer than its limit. Peaks of the sending program on a Mac with the default limit of 4 MiB, before and after, medians of six rounds: 10.3 MB and not 11.3 for a stream that never stops, but 5.9 and not 4.8 for one that sends 600 KB or 1 MiB and then pauses for 0.3 s. With twice as large and the same limit both were as before. With iroh's limit of 1.25 MB the stream that never stops needed 5.0 MB and not 7.0, 1 MiB every 3 s 5.0 and not 4.7, twelve rounds each. Measured on 29 December 2026.
- **An ACK that waits when one packet came alone.** It leaves after an eighth of the round trip, and so mostly alone: whoever presses keys sends two packets for each. noq lets a single packet wait for 25 ms and answers from the second on at once. That is all the time a sender's timeout allows for it, so on a machine that wakes late the sender asks again though nothing was lost. In our simulation of single packets, 60 lines with round trips from 0.1 to 100 ms, no such needless question came as long as both ends woke in time. Where they woke late there were 1,365 with 25 ms, 317 with 6 ms and 245 with the eighth, for some 527,000 packets. The ACKs that had a packet of their own were 257,000, 282,000 and 392,000. So it would save much where something is sent every few milliseconds, or answered after a few, as a shell does. It is left out because of the questions, not because it saves nothing.

## Not verified

- **Speed:** measured at 0.1.0, and on one Mac only: from memory to memory, one stream without sockets, against biroh's binding of ngtcp2 (`tools/interop/run.sh … speed`), and over UDP on loopback through `line.c`, against iroh 1.7.0 and that binding. Beside iroh 1.7.0, both with their default, CUBIC, on seven simulated lines and on a busy Mac: of 21 rows, which are the stream, the median and the slowest key press on each line, bquic was ahead in 10, level in 11 and behind in none. Each row is 18 to 30 pairs run at the same moment. Ahead or behind takes a clear sign over the pairs and a median difference of at least 0.5 %; that least difference was added after the first rows, when a stream had been behind by 0.00 %. On a quiet Mac 0.1.2 was measured once, over UDP on loopback with no line between and through biroh, in ten rounds. Beside iroh 1.7.0 it was ahead in all ten on every row: a key beside a stream came back in 0.32 ms in the median, with iroh in 2.8, and the stream carried 1,078 MB/s, with iroh 310. Beside biroh v0.2.2, which has ngtcp2, that key was 14 % sooner in all ten, and the stream 4 to 5 % slower in all ten: bquic looks at what came in after every burst of 64 packets, so that a key does not wait. The seven simulated lines are still to be measured on a quiet Mac. Nothing was measured over a real network. The numbers in the tests come from a simulation.
- **Certificates of the system:** when no roots are given, the system's are taken. That they refuse a certificate of ours is tested, that they take a real server's is not.
- **A real iPhone:** nothing ran on one. The example is built and linked for it, no more. No app was sent to Apple.
- **Real networks:** every packet so far stayed on one machine. No real router and no real relay was in between.
- **Other peers:** it has met iroh 1.7.0, ngtcp2 (`tools/interop`) and itself, no other QUIC implementation.
- **Congestion marks** (ECN): `bquic.recovery` has the rules, tested by themselves, between two sockets on one machine each packet kept its mark, and iroh counted ours rightly. No router has set one.
- **The C** was run under the address and the undefined behaviour sanitizer with all these tests (`blood test --asan`, `--ubsan`, as in the CI), on macOS and on Linux on x86-64 and arm64. The OpenSSL in it was not built for them, so only what bquic's own C does is watched in full.
