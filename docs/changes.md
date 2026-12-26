# Changes

## 0.1.2, 26 December 2026

Take it if you use 0.1.0 or 0.1.1, above all in a server that anybody may connect to. Nothing in the interface has changed.

### Mended

- **A client could have a server flood somebody else.** After its handshake it could write a false sender's address on a packet, and the server sent up to 27 times as many bytes there. Now three times is the most, as RFC 9000 demands, whatever is in the packets. Since 0.1.0.
- A server could fall silent towards a client that only listens, when the client's router gave it another port, or when somebody who sees the packets sent one of them on from elsewhere. It stood still until the client's next packet, and without a keep-alive, when none came, the connection was lost after its idle time. Now the server asks at the new address however little came from there, and goes back to the old one if nobody answers. Since 0.1.0.
- A peer could make the other end remember ever more connection ids that were to be given back, which cost memory and time. Now the connection ends when there are too many. Since 0.1.0.
- A connection could end with the error 0x09 though nobody had done anything wrong: when a client's address changed in the first moments after the handshake, and the server's list of new connection ids arrived twice or out of order. Since 0.1.0.

## 0.1.1, 26 December 2026

Take it if you use 0.1.0: any peer could make 0.1.0 hold ever more memory, and it could keep a core busy after a path went silent.

### Mended

- A peer got room for a new stream as soon as its last one had arrived, read or not, so it could make the other end hold any number of them. Now it gets it when the application is done with the stream. **Look at your code:** a stream that is neither read to its end nor stopped counts against `initial_max_streams_*` for as long as it lies, and a peer that has used them all up waits. For a stream that the peer reset, take `StreamClosed` from `next_event`. Write afterwards.
- A write hung for good towards a peer whose window for all streams was below about 18,200 bytes.
- The token of a closed path's connection id, or of one never used, ended the whole connection when it came as a stateless reset. Somebody on the way who sees the packets could bring that about shortly after a path was closed. It cost the connection, no data and no keys. Since 0.1.0.
- With two paths, when the peer was suddenly gone and data were under way, `next_expiry_ns` stayed in the past for seconds, so that a program that goes by it kept a core busy: a laptop that leaves its Wi-Fi while sending.
- During the handshake, bytes from another address counted for how much may go to an address nobody has proven.
- What followed a goodbye in the same datagram could make `read_packet` fail.
- Several paths with connection ids of no length are answered with PROTOCOL_VIOLATION, and no `PathStatus` comes after `PathClosed`.
- Timeouts while the length search is out no longer make packets shorter for ten minutes.

### New

- The OpenSSL libraries for Linux on arm64 are in the repository: a program that depends on bquic links there too.
- 98 more tests, most of them written after what noq asks of itself.

### Known

- The test "iroh comes back to us with 0-RTT, taken or not" can fail now and then. We are meant to refuse there, and when our refusal is quicker than the next two calls of iroh's test program, that program ends before it says so. bquic does nothing wrong then. Mended after this release.

## 0.1.0, 26 December 2026

The first release. What it does and what was not verified is in [`status.md`](status.md).
