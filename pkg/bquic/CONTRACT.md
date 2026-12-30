# The contract between bquic, bquic.wire and bquic.recovery

Names and shapes the three packages meet on. Who changes one changes it here. Everything not listed is private to its package.

- `bquic.wire` turns bytes into values and back. It keeps no state of a connection.
- `bquic.recovery` decides what was acknowledged, what is lost, and how much may leave when. It sees no bytes.
- `bquic` has the state: handshake, streams, connection ids, paths, timers.

`bquic.native` is all the C there is: OpenSSL's libraries, one AES block, and calls to the system.

`bquic` depends on the other three. `wire` depends on `native`, for the header's mask. `wire` and `recovery` don't know each other, so a list of acknowledged ranges goes between them as plain numbers.

## Rules for all three

- Time is `now: u64`, nanoseconds of a clock that only goes forward. The caller brings it. Nobody reads a clock.
- No sockets and no randomness in `wire` and `recovery`: random bytes come in as an argument.
- Whatever reads bytes from the network **fails, it never traps**. Lengths are compared before they are added (`len > src.len() - at`, not `at + len > src.len()`). Each such function has a fuzz test.
- On the path of every packet nothing is allocated once buffers have grown: output goes to a `mut` argument that the caller keeps and uses again.
- No views in fields. A frame that carries data says where it lies in the packet, `at` and `len`.
- A path is known by its number, `u32`. Path 0 is the one the handshake ran on. Without multipath it is the only one, and everything about it is as in RFC 9000.

## In place of quic

`quic` is the package in biroh's `vendor/quic`, on ngtcp2. What it offers, bquic offers under the same name, with the same arguments and the same meaning, but for this table. It was compared with biroh v0.2.1 (1a8c323), name by name, and by the tests named below it.

To put `iroh.live` on bquic: depend on `bquic`, `bquic.wire`, `bquic.native` and `bquic.live` instead of `quic`, and write each name with the package from the first rows.

| Name | `quic` | bquic | Why |
|---|---|---|---|
| `Native` | `quic.Native` | `bquic.native.Native` | All C is in a package of its own |
| `Client`, `Server`, `ServerEvent` | `quic` | `bquic.live` | Only they need sockets and a clock. `bquic` needs no capability |
| `ConnectionId`, `StreamId`, `StreamDir`, `Role`, `PacketHeader`, `PacketKind`, `parse_packet_header` | `quic` | `bquic.wire` | `wire` cannot depend on `bquic`, and Blood has no second name for a type |
| What those fail with | `quic.Error` | `bquic.wire.Error`: `Truncated`, `Malformed`, `Unsupported` | The same |
| Capabilities | `.Clock`, `.Fs`, `.Net` | `bquic.live`: `.Clock`, `.Net`. The others none | No file is read. A workspace whose `http.tls` got `.Fs` by way of `quic` has to grant it itself |
| `needs { Native }` | nearly every function | only where TLS or a cipher runs | A caller that names it too often is still right |
| Length of our connection ids | 16 bytes | 8: `bquic.CID_LEN` | Eight bytes less in each packet to us. Pass `CID_LEN` to `parse_packet_header` |
| `parse_packet_header` | reads as far as the token | also the length after it, and fails when that is wrong | One datagram can hold several packets: `end` says where this one stops |
| `PacketHeader.token_offset` | `token_offset` | `token_at`; `pn_at` and `end` are new | The fields' names in `wire` |
| Header of an unknown version | the kind that its bits would mean in version 1 | kind `.Unknown`, with both ids | Nobody knows the kinds of another version |
| `encode_varint`, `decode_varint` | there | `bquic.wire.put_varint`, `take_varint` | They append and move on. `put_varint` asks for a number below 2^62 by `requires` |
| `TransportConfig.address_discovery` | one switch: a client asks, a server tells | `take_observed` and `send_observed` | iroh's peers do either in both roles |
| `Connection.report` | the server's application tells the client | none: `send_observed` tells by itself, also after a move | One call less to forget |
| `Event` | 10 kinds | also `StreamDelivered`, `DatagramWritable`, `PathOpened`, `PathClosed`, `PathStatus`, `AddressAdded`, `AddressRemoved`, `ObservedAddress` | New abilities. A `match` needs an arm for them |
| `ServerEvent` | 9 kinds | also `Called` | The same. It only comes with `ServerConfig.hold_callers` |
| `Server.bind` | | also `needs { std.sys.Clock }`, as `drive_once` does | A Retry's token has a time in it |
| Many handshakes at once | each caller is let in | from 256 unfinished ones on a new caller first gets a Retry: `ServerConfig.retry_above` | A flood of made-up addresses takes no places |
| `Connection.write_packets_batch`, `PacketBatch` | there | none: `write_burst` | `write_burst` does the same, and marks for ECN |
| `Connection.max_datagram_size` | the longest frame | the longest message: what `send_datagram` takes | The frame's head differs in length, and the caller has only the message |
| `Connection.read_packet` when the connection is over | fails with `.Closed` | does nothing | A late packet is no error. `close_info` tells the reason |
| When an ACK goes out | after ten packets or 25 ms | also after an eighth of the round trip | The sender hears sooner of what arrived. On a line without delay each packet is acknowledged |
| `ClientConfig.ca_file` | there | none: read the file into `ca_pem` | It would need `.Fs` |
| `ClientConfig.alpn`, `ServerConfig.alpn` | `["h3"]` unless set | has to be named | bquic knows no application |
| Text in `TlsError` for a wrong raw key | `TLS 1.3 handshake or verification failed` | `the peer holds another key` | It says what is wrong. Compare the kind, not the text |
| Congestion control unless set | `.Cubic` | `.Cubic` | No difference. biroh sets `Config.congestion` itself |
| BBR's measuring of the line, every ten seconds | halves its window each time | not while the round trip stays the shortest it has seen, and it ends as soon as a round trip is that short again | Nothing new would be learned. A key pressed beside a stream does not wait for it |
| `ConnStats` | | also `probe_rtts`, `udp_recv`, `udp_bytes_recv`, `frames_sent`, `frames_recv` | The frames by kind (`FrameStats`), as noq counts them; `PathStats` has them for one path. What was lost is of all paths, those that are over too |
| Keys for Wireshark (`SSLKEYLOGFILE`) | none | none, on purpose | It would write every connection's keys to a file, in programs whose users did not ask for it. Should debugging need it, then as a switch when building tests, never as an environment variable of a shipped program |
| Many datagrams in one call, which noq has | none | none: call `send_datagram` and `recv_datagram` in a loop | noq saves a lock for each datagram that way, and bquic has none. What goes out in one `write_burst` is the same |
| qlog | none | `TransportConfig.qlog` and `Connection.take_qlog(mut out)` | bquic writes no file: the application takes the log piece by piece, after each turn and once before `destroy`. It holds the addresses of both sides, the connection ids and why the connection ended, but no content: think of that before you pass one on |
| `ERR_*`, `VERSION_2`, `DEFAULT_MAX_CONNECTIONS` | constants | none; `max_connections` is 1,024 unless set | biroh uses none of them. Codes are numbers as in RFC 9000, 20.1 |

These tests came along from `vendor/quic`, 54 in all:

| File | Tests | Here |
|---|---|---|
| `burst_tests` | 7 | `burst_tests`, word for word: 7 pass |
| `conn_tests`, `discovery_tests`, `migrate_tests`, `pipe_tests`, `raw_key_tests`, `retry_tests`, `varint_tests` | 30 | `from_quic/`: 30 pass |
| `endpoint_tests` | 10 | `live/endpoint_tests`: 10 pass |
| `server_policy_tests` | 7 | `live/policy_tests` and `parts_tests`: 5 pass, written anew on public functions, as they called private ones. 2 do not apply |

Changed in them, beyond the names of the first rows:

- `varint_tests`: `wire`'s functions and errors, and headers that have a length.
- `discovery_tests`: the server tells by itself. Instead of calling `report` a second time, the client moves.
- `conn_tests`: the length of a datagram's message. The test that counts ACKs first gives both sides a round trip of a millisecond.
- `endpoint_tests`: three look into the server and use its fields' names here.

The two that do not apply: one splits an array of C addresses into runs for `write_packets_batch`, which `Burst.alike` does here, with its own tests. The other calls the function that checks the ALPN a server chose. OpenSSL refuses a wrong one, which "without a protocol in common both sides learn why" shows.

## The functions of quic

`needs { Native }` stays where TLS is touched.

| Group | Functions |
|---|---|
| Contexts | `ClientTlsCtx.with_raw_key`, `.close`; `RawKeyCtx.new`, `.to`, `.close` (new: our key once, for clients that call many peers; each `to` names the peer, and only that one is taken); `ServerTlsCtx.with_raw_key`, `.close` |
| Making one | `Connection.client_with_tls`, `.server_with_tls` (takes the client's first packet in by itself), `.server_marked` (the same with its ECN mark), `.server_after_retry`, `.destroy`; `write_retry`, `write_version_negotiation` |
| Packets | `Connection.read_packet`, `.read_marked`, `.write_packet`, `.write_burst` |
| Time | `Connection.next_expiry_ns`, `.handle_expiry` |
| State | `Connection.role`, `.is_handshake_completed`, `.is_closing`, `.is_draining`, `.is_closed`, `.close_info`, `.negotiated_alpn`, `.negotiated_group`, `.peer_raw_key`, `.peer_certs`, `.shown_certs`, `.awaits_word`, `.remote_params`, `.stats` |
| Streams | `Connection.open_bidi_stream`, `.open_uni_stream`, `.stream_write`, `.stream_finish`, `.stream_read`, `.stream_reset`, `.stream_stop_sending`, `.stream_state`, `.streams_bidi_left`, `.streams_uni_left`, `.max_data_left` |
| Datagrams | `Connection.send_datagram`, `.recv_datagram`, `.max_datagram_size` |
| Paths | `Connection.migrate`, `.remote_addr`, `.local_scids`, `.initiate_key_update`, `.seen_at` |
| Pipes | `TlsPipe.export_keying_material` (new: 32 bytes that both ends get alike, once the handshake is over) |
| Events and ending | `Connection.next_event`, `.close` |
| Sockets | `Burst.new`, `.len`, `.is_full` (ask it and not `len` whether there may be more: on Linux one `receive` can bring over a thousand packets), `.packet`, `.addr`, `.local`, `.ecn`, `.alike`, `.piece`, `.receive`, `.send`, `.send_told` (says how many packets the socket did not take, and the system's number for why), `.send_on`; `tune`, `beside`, `send_one`, `send_error`, `peer_of`, `own_addr` (a socket's own address; one from `std.sys.dial_udp` says from which of ours the system would send), `network_news` (new: a socket with something to read when a network changes) |

Types: `TransportConfig`, `RawKeyConfig`, `Error`, `Event`, `CloseInfo`, `ConnStats`, `RemoteParams`, `StreamState`, `StreamRead`.

`bquic.live` has `Client` and `Server` for programs without sockets of their own, with all the functions of `quic`'s. New: `Server.set_tls` for a new certificate while it runs.

New, for whoever wants a connection, before there is one: `Caller`. It needs no server and no socket, only the packets.

```blood
pub fn Caller.new(packet: [u8], ecn: Ecn, local, remote: SocketAddr, now_ns: u64) -> Caller needs { Native } fails { Error }
pub fn Caller.add(mut c, packet: [u8], ecn: Ecn, remote: SocketAddr, most_bytes: u64) -> bool needs { Native }
pub fn Caller.dcid, .local_addr, .remote_addr, .came_ns, .size, .hello -> Option<Hello>, .is_proven, .may_retry
pub fn Caller.check(mut c, rules: TokenRules, wall_ns: u64) -> Proof fails { Error }   // then .trust(mut c) for a Token not used before
pub fn Caller.accept(move c, tls: ServerTlsCtx, transport: TransportConfig, now_ns: u64) -> Connection needs { Native } fails { Error }
pub fn Caller.refuse(c, mut out: Bytes, code: u64 = REFUSED) -> u64 needs { Native }
pub fn Caller.retry(c, rules: TokenRules, wall_ns: u64, mut out: Bytes) -> u64 needs { Native } fails { Error }
```

- Whoever has the sockets keeps callers by `dcid`, and gives `add` all that goes there. To ignore a caller, drop it.
- `hello` is None until the first message is whole. With X25519MLKEM768 that takes two packets. It may never become whole: give the caller up by `came_ns`.
- How many callers and bytes there may be is for whoever keeps them, by `size`. `bquic.live.Server` takes 65,536, 10 MiB for each and 100 MiB for all.
- `wall_ns` is the time since 1970, and not `now_ns`. A time before 2020 is an `InvalidArgument`.
- `TokenRules`: the secret, and how long the tokens count, 15 s for a Retry's and two weeks for the others unless set.

New, for clients that come back (RFC 9000, 8.1.3):

```blood
pub fn address_token(rules: TokenRules, remote: SocketAddr, wall_ns: u64) -> Bytes needs { Native } fails { Error }
pub fn Connection.give_token(mut c, token: [u8]) fails { Error }                  // server, after the handshake
pub fn Connection.next_token(mut c) -> Option<Bytes>                              // client, as next_ticket
pub fn Connection.client_returning(tls, server_name, transport, local, remote, now_ns, ticket: [u8], token: [u8]) -> Connection needs { Native } fails { Error }
pub fn UsedTokens.new(most: u64) -> UsedTokens
pub fn UsedTokens.take(mut u, id: [u8; 16], until_ns: u64, wall_ns: u64) -> bool fails { Error }
```

- A token is for an address without its port. It shows where the client is, so there is no Retry and no limit of three times what came. It says nothing about who the client is.
- `Caller.check` gives `Proof.Token`. It counts after `Caller.trust`, and whoever calls that has to know that it was not used before: with `UsedTokens`, or a record of their own that outlives a restart.
- A lost token goes again. A client keeps the newest 8, each of 512 bytes at most, and drops what comes twice.
- `bquic.live.Server` gives two to each client and does all this by itself. `ServerConfig.tokens` sets a secret that outlives it. `Client.next_token` and `ClientConfig.token` are the other side.

`bquic.live.Server` with `ServerConfig.hold_callers` tells of each with `Called`, and waits for `accept`, `refuse`, `retry` or `ignore`. `Server.caller` gives the `Caller`.

New, for a socket at 0.0.0.0 or [::]: `Burst.local(i, here)` is `here` with the address of ours that packet `i` came to. Given to `Caller.new` and `read_marked`, it becomes the path's, and `Burst.send` sends from there. `send_one(fd, packet, local, remote)` does the same for one packet that no connection wrote.

- A path that began at 0.0.0.0 or [::] takes the address of the first new packet that opens. That is no move. Later only `migrate`, or the client's own move at a server, changes it.
- A client that passes `here` itself leaves the choice to the system for each packet, and so lives on when its network changes. `bquic.live.Client` does that, `bquic.live.Server` uses `Burst.local`.
- With `send_on` nothing changes: its socket has one address.

New, for multipath (`TransportConfig.max_paths` above 1, and the peer wants it too): `Connection.is_multipath`, `.open_path(local, remote, backup, now) -> u32` (client only), `.close_path(id, code, now)`, `.set_path_backup(id, backup)`, `.paths()`, `.addressed()` (from and to of the packet written last), and the events `PathOpened`, `PathClosed`, `PathStatus`. `answered_from(local, remote)` is for a client that sends its first packets to several addresses at once: it names the one that answered, before the handshake is confirmed, and changes nothing else. **A client takes nothing from an address of the server that it does not know** (RFC 9000, section 9): that of the path, the one that the first answer came from while the handshake lasts, and the one that `migrate` is asking. With NAT traversal it takes packets from anywhere once the handshake is confirmed. So the address given to `read_packet` has to be the one the packet came from. `migrate` stays: with a peer that has multipath it opens a path and moves there, with others it is RFC 9000's migration.

New, to raise a limit: `Connection.set_max_paths(n, now)` allows more paths at once while connected, at most 256, and never fewer than before.

New, when the machine's network changes: `Connection.network_changed(lost, now)`. `lost` are the ids of the paths that lead nowhere now, such as one whose `PathInfo.local` is no address of ours any more; ask `paths()` before the call. With multipath they are given up with PATH_UNSTABLE_OR_POOR, and a client opens another to the same address for each; the last path stays if that is not possible. All others are asked at once. Until the next packet comes in, `addressed()` then gives 0.0.0.0 or [::] as our address, with the same port: the system chooses. An application that goes by our address to find the right socket has to know that.

New, for direct paths (`max_peer_addresses` above 0 on both sides, needs multipath): `Connection.add_address(addr)`, `.remove_address(addr)`, `.peer_addresses()`, `.reach_out(now)`, and the events `AddressAdded`, `AddressRemoved`. The server's `add_address` tells the client at once. Only the client begins a round, with `reach_out`, and it needs an address of its own first. A path that is found comes as `PathOpened` and is a backup until `set_path_backup(id, false)`. An address of the server that comes while a round is under way joins it; a round lasts about 4 s if nobody answers. When to begin the next one is the application's to decide: when an address of its own changed, or when no path was found. `reach_out` asks every address at once, so don't let `AddressAdded` begin one each time, or the server sets your client's pace. Allow a few rounds at once, five as the server does, and then one every 5 s. The first address that a round gets is asked at once; one that comes later waits for the round's next turn, up to 2 s, and one that comes after the round for the next `reach_out`. A server does so by itself: it asks for five rounds of a client at once, then for one every 5 s; one that comes sooner waits for its turn, and a newer one takes its place. That is for rounds that name `max_peer_addresses` addresses; one that names fewer counts as that part of a round.

New, for address discovery: `send_observed` and `take_observed`, each on its own, and the event `ObservedAddress { path, addr }`: where the peer sees us.

New, for the order of streams: `Connection.set_stream_priority(id, priority)`, higher first and 0 to begin with, and `.set_stream_incremental(id, incremental)`: whether the stream takes turns with those of its priority or goes before them as a whole. `TransportConfig.send_fairness` is what a new stream begins with, and `StreamState` says both. Among streams that take turns, one with at most 1,000 bytes to send does not wait behind those with more. `Connection.set_stream_affinity(id, affinity)` binds a stream's data to one path, a backup too, or holds it back (`StreamAffinity`). When that path closes, the stream waits until the application binds it anew. The longest packet is searched for on every path that is proven, a backup too.

When the peer may open another stream: for each of its streams that is over, once the application is done with it. That is when it read the stream to its end, stopped or reset it itself, or, if the peer reset it, took its `StreamClosed`. Write afterwards, since the word to the peer is owed then. Streams left unread count against `initial_max_streams_*` for as long as they lie.

When the program is stopped while its clock goes on, as a virtual machine or an app in the background may be, a connection leaves that time out: whoever is called more than a second later than `next_expiry_ns` asked for was stopped from then on. Round trip, paths and timeouts are then as before the stop, and every path is asked at once. It is over at once if one stop took as long as the idle timeout, whatever is called first: nothing more is sent then, and old packets count for nothing. If only the whole silence was that long, or several stops together, every path is asked, and the peer has five seconds, or three probe timeouts if that is longer, for an answer. A program that is up to a second late loses nothing, and one that always comes later than that learns of a peer's end after at most twice the idle timeout. noq takes the time of the stop for a round trip.

When the peer says goodbye, one `write_packet` more has something to send: the answer, by which the peer knows at once that it was heard. Whoever said goodbye first is `is_draining` when that answer came, and need not wait any longer. Until then it `is_closing`, and `next_expiry_ns`, `handle_expiry` and `write_packet` say the goodbye again after each timeout, three times in all. After three timeouts it is over. `bye_unsent` makes it due again after 1 ms, for a socket that did not take it. It is no reason of the peer's: `close_info` stays empty.

**Send one burst, then read.** `write_burst` gives up to 64 packets and says whether there are more. Whoever asks until nothing is left sends a whole window, a thousand packets or so, before it looks at what came, and a key press or its echo waits that long. So: one `write_burst`, read what is there, then the next, without a wait in between when there was more.

New, for settings: `TransportConfig.initial_rtt_ms`, `.initial_packet_size`, `.packet_size_search`, `.send_window` (all streams together), `.datagram_send_buffer` and `.datagram_receive_buffer` (bytes, each datagram counts 64 more than it is long). While connected: `Connection.set_max_streams(uni, n)`, `.set_receive_window(n)`, `.set_send_window(n)`; a limit that the peer was told is never taken back. `Connection.send_datagram(data, drop_oldest)`: without the second it fails with `WouldBlock` when full, and `Event.DatagramWritable` says when there is room. `TransportConfig.allow_spin` (the spin bit; off, where noq has it on), `.pad_packets` (each packet with more than an ACK as long as the path takes) and `.handshake_buffer`.

New, for losses: `TransportConfig.loss_packets` (3) and `.loss_round_trips` (1.125) say when a packet counts as lost: when one so many later has arrived, or after so many round trips. `.persistent_timeouts` (3) says after how many timeouts without an answer sending begins anew. Below 3, below 1 or above 100, and 0 are `InvalidConfig`.

New, for the length search: `TransportConfig.packet_size_most` (0: up to `max_udp_payload_size`), `.packet_size_least` (1,200: what every path here is known to carry, and never doubted), `.packet_size_step` (20: how close is close enough), `.packet_size_again_ms` and `.packet_size_black_hole_ms` (600,000 and 60,000, as with noq: how long after a search the next begins, and how long after long packets stopped arriving). A least length that a path does not carry ends the connection there: nothing shorter is tried.

New, for a top rate: `TransportConfig.max_send_rate`, bytes a second for the whole connection, over all paths together (0: none, else from 1,200). noq's `max_outgoing_bytes_per_second` holds for each path by itself. Packets that only acknowledge neither count nor wait, those after a timeout count and do not wait, and a small packet still goes before bulk. Paths that have something to send take turns.

`CongestionControl.Reno` is there for whoever wants the plain one of RFC 9002, section 7. It ends its first slow start as CUBIC does (RFC 9406). CUBIC is no slower (RFC 9438, 4.3).

New, to look at a connection: `Connection.path_stats(id)`. New, for the application's own keys: `Connection.export_keying_material(label, context, len)`.

New, for ACKs (draft-ietf-quic-ack-frequency): `TransportConfig.ack_frequency`, an `AckFrequency { threshold, max_delay_ms, reorder }`, asks the peer how often to acknowledge, if it takes such wishes. Fewer ACKs cost both sides less, and a loss is noticed later. Without it nothing is asked. We always take the wishes of a peer, and then its word goes before our own rule: also the first ECN mark of a row is told at once, and not each one.

New, for ids: `TransportConfig.cid_lifetime_ms` (off). Ids of ours that are older are replaced on every path, so that whoever sees the packets pass cannot follow a connection by them for longer. `ScidsChanged` and `local_scids()` tell of it as always. noq has a timer for this. Here the change goes along with the next packet that has something to say: a timer would keep a silent connection alive for ever.

New, for a client that has a socket for each connection: `TransportConfig.empty_cid` (off). It gives itself no connection id, and each packet that comes is 8 bytes shorter. All that comes to the socket goes to `read_packet`, whatever it looks like: `local_scids()` is empty, and a stateless reset is found by its token in what comes from the server's address. Not for a server, and not with `max_paths`.

New, for a server that would rather be called elsewhere: `TransportConfig.preferred_v4` and `.preferred_v6` name an address for each family (RFC 9000, section 9.6), and a client with `.follow_preferred` (off; noq's client never goes) asks there after the handshake and goes there once it has an answer. Without it `RemoteParams` still names the addresses, and `Connection.migrate` goes there. What comes to that address has to reach the same connection, with that address as `local`: one socket at all addresses does, and with two sockets `Connection.addressed()` says which one a packet leaves from. The server goes on from the old address until the client has answered at the new one.

New, for ECN: `Burst.ecn(i)` gives the mark a packet came with, and `Connection.read_marked(packet, ecn, local, remote, now)` takes it. `write_burst` marks what goes out and `Burst.send` puts it on the wire. `read_packet` is `read_marked` without a mark: then the peer hears of none and stops marking, and nothing else changes.

New, for a server that has lost its connections: with `TransportConfig.reset_key` set, `Resets.new(key, per_second, now)` and `.answer(packet, mut out, now)` answer a packet that belongs to no connection, and the peer ends its side at once. Keep one for each socket: it gives no more than `per_second` answers, whoever asks. After closing a connection give no answer for its ids for about three seconds: on several paths a reset can overtake the goodbye, and then the peer never learns the code and the reason.

New, for many connections on one socket: `Connection.is_reset(packet, remote)`. A stateless reset names no id of ours. So when no connection knows the id of a packet, ask each connection with that peer, and give the packet to the one that says yes.

New, for streams: after an `open_…_stream` failed with `StreamLimit`, the event `StreamsAvailable { uni }` says that the peer allows more of that kind.

New, for 0-RTT. Client: `Connection.next_ticket()` gives tickets some time after the handshake, each for one later connection by `Connection.client_with_ticket(..., ticket)`. If `.can_send_early()` is true then, streams can be opened and written to at once. `.early_taken()` tells whether the server took it. If not, everything goes again by itself after the handshake; streams beyond the server's new limits get `StreamReset`. A ticket is as secret as a key. Server: `TransportConfig.early_data`, and one `ServerTlsCtx` for all connections. A ticket counts while the server's own transport settings are as they were, and not after a restart. What comes before `is_handshake_completed` may be a copy that somebody sent again, and `peer_raw_key` is not known yet: the application has to wait with whatever must not happen twice.

New, for tickets without 0-RTT: with `TransportConfig.resume` a server gives each client one ticket, also without `early_data`, and a client with a ticket sends nothing early unless it has `early_data` on too. The handshake then proves no key and no certificate anew; `.is_resumed()` tells at either end whether it was one of these. `peer_raw_key` and `peer_certs` say who it was when it last proved that, so whoever turns somebody away has to look each time. At our server that is at most two hours ago: a ticket given to a client that came with one ends when that one would have, with 0-RTT too. A client goes by what the server says, and another's server may renew without end. Our server remembers 256 tickets, those that end last, at about 1.5 KiB each with raw keys; `ServerTlsCtx.limit_tickets(most, seconds)` sets both, before the first connection. A ticket counts once at the server, except that without 0-RTT two connections that bring it at the same moment, on two threads with one context, can both go on with it; the client has to use each once as well, or whoever watches the line sees that both connections are its own.

New, for certificates of clients: with `ServerConfig.client_ca_pem` a server asks each client for one, with `client_cert_optional` it also takes those that have none. `ClientConfig.cert_pem` and `.key_pem` are what a client shows. `Connection.peer_certs()` gives the certificates that prove the peer, at either end. A client that is refused was connected before: it hears `Closed` with 0x174 when it showed none.

New, for certificates that were taken back: `ClientConfig.revoked_pem` and `ServerConfig.client_revoked_pem`, lists (CRLs) in PEM, one from everybody who signs on the way to the root. The root itself is not looked up, not even on its own list: you trust it because you gave it. The peer hears 0x12c when it is on one, 0x130 when there is no list for it, 0x12d when the list has run out. A server takes newer lists while it runs: `ServerTlsCtx.add_revoked` or `live.Server.add_revoked`; when that fails nothing has changed. A file with a damaged list, or with anything else than lists and comments, is refused. So is a list that OpenSSL would pass over without a word: a delta list, an indirect one, one for some reasons only or for attribute certificates, one whose scope says nothing or whose dates are not written as RFC 5280 wants them, and one with something critical in it that OpenSSL does not know. A list with a wrong signature is refused too, and so is one whose signer is not among the roots you gave (`ca_pem`, `client_ca_pem`). One true and usual list is refused as well: when a root was renewed with the same key, and the list names the issuer and number of the root's other certificate, for OpenSSL cannot go by it. Have the list name the key alone, or give only the certificate that it means. While both of the root's certificates are among the roots, a list that names issuer and number is refused whichever it means. For lists by an authority between a root and the peer, put that authority's certificate among the roots as well. If you do not have it, `unknown_signers_unchecked` takes such lists without a check, for the authority's certificate comes with the handshake only. What that gives up: one flipped bit in the signer's name turns a root's list into one by somebody unknown, which then counts for nobody and without a word, so whoever is on it gets in while an older list of the root is still good. A list that means another certificate of its signer than the one in the handshake is taken too and counts for nobody. And when two lists by such a signer name its key differently, nobody here can tell that they belong together: both stay, and the older one counts again when the newer one has run out first. When only one of the two names the key, a newer one that ends first is refused. A false list takes back nobody's certificate, but if it does not say which key signed it, all below that authority are refused (0x133) until a newer true one comes. A file that was cut between two lists looks whole, and nobody can see that, nor when a scrap of the second is left that is shorter than a line: say how many there have to be, with `revoked_lists`, `client_revoked_lists` or the second argument of `add_revoked`, or keep each list in a file of its own. Of two by the same signer and for the same certificates the newer one counts alone, also when it ends first, and the older one goes. A list that is not newer than the one that counts is refused, unless it is that one. In one file the order says nothing, but two different lists with the same date are refused. A list whose date lies ahead counts only from its date on, and until then the older one does; if it ends before that one, it is refused until its date has come. A list for one distribution point counts only for certificates that name that point, and one for users only or for authorities only counts for those alone; for all others an older list without such a limit counts. Lists with different limits stay side by side: for a certificate that both are for, the newer one counts while it is good, and after that the other one; with the same date it may be either. Give newer lists before the old ones run out, for once none is good the server refuses everybody. A client makes a new context instead. Tickets from before other lists do not count, on either side. But a ticket still counts when its list has only run out, until the ticket ends. With `pin_ca` the pinned certificate itself is not looked up, only those below it. Two choices give up a part of this, at either end, and both are off: with `without_list_accepted` whoever there is no list for is taken, so that nobody notices a list that is missing, and together with `unknown_signers_unchecked` not a damaged one either; with `issuers_not_looked_up` only the peer's own certificate is looked up, and not those above it. What is on a list that is looked at is refused as ever, and so is whoever is on none because the list has run out.

New, for certificates of clients that TLS does not check: `ServerConfig.client_cert_unchecked`, instead of `client_ca_pem`. The client has to have the key of the certificate it shows; who signed it, for what, for whom and until when is for the application to look at. So it goes only with `check_peer`: without it `Server.bind` and `Connection.server_with_tls` fail with `InvalidConfig`, and so does `TlsPipe.server`. `shown_certs` has what the client sent, `peer_certs` stays empty.

New, for a check of the application's own: `TransportConfig.check_peer`. After TLS has checked the peer comes `Event.PeerToCheck`. `peer_raw_key`, `peer_certs`, `shown_certs` and `negotiated_alpn` answer from then on, and `awaits_word()` is true. `accept_peer(now)` lets the handshake go on; `refuse_peer(now, alert)` ends the connection, and the peer hears 0x100 + `alert`, 0x131 if you name none. Write packets after either. A server does not take a client for connected while that one still waits for its own application. A client has completed its side when the server's application is asked, so it hears of a refusal as `Closed`. 0-RTT data comes before the check. Without a word the connection ends after `handshake_timeout_ms`, or after the idle timeout if that is sooner. A word that comes later fails with `Timeout`. Whoever waits holds at most 16 packets, and `live.Server` counts it as an unfinished handshake for `retry_above` and `max_connections`. What the peer sent meanwhile is acknowledged with the time it waited. noq believes only 25 ms of that, so an iroh client whose data waited takes some of your time for a longer path at first. `live.Client.connect` returns when the word is due, and `live.Server` tells `PeerToCheck { conn_id }`; both have `accept_peer` and `refuse_peer`.

New, for flow control: `max_connection_window` lets the room for all streams together grow from `initial_max_data`, as `max_stream_window` does for one. Off unless set.

`initiate_key_update` fails until the peer has acknowledged something under the present keys and the old ones are gone, three PTOs after a change, also after one of the peer's (RFC 9001, 6.5).

## What bquic.wire offers

What touches a header key `needs { bquic.native.Native }`; `open` does not.

```blood
pub enum Error { Truncated, Malformed, Unsupported, Crypto }

// Numbers
pub fn varint_len(x: u64) -> u64
pub fn put_varint(mut out: std.bytes.Bytes, x: u64)
pub fn take_varint(src: [u8], mut at: u64) -> u64 fails { Error }

// Ids. Copy, no heap.
pub struct ConnectionId   // .from_bytes([u8]) fails, .len(), .to_bytes(), .write_to(mut Bytes), .byte(i); Eq, Hash
pub struct StreamId       // as in quic: .from_raw, .raw, .initiator, .direction, ...

// Headers. One datagram may hold several packets: `end` says where this one stops.
pub fn parse_packet_header(packet: [u8], cid_len: u64) -> PacketHeader fails { Error }
pub struct PacketHeader { kind, version, fixed_bit, dcid, scid, token_at: u64, token_len: u64, pn_at: u64, end: u64 }
pub fn put_long_header(mut out: Bytes, kind: PacketKind, dcid: ConnectionId, scid: ConnectionId, token: [u8], pn: u64, pn_len: u64) -> u64
    // gives the place of the length field: two bytes, filled in by `seal`
pub fn put_short_header(mut out: Bytes, dcid: ConnectionId, pn: u64, pn_len: u64, phase: bool, more: u8 = 0)
pub fn pn_len(pn: u64, largest_acked: Option<u64>) -> u64

// Protection. Secrets come from OpenSSL's handshake; everything after them is wire's.
pub enum Suite { Aes128, Aes256, ChaCha20 }
pub linear struct Keys                                                   // packet key, iv and header key of one direction
pub fn Keys.initial(dcid: ConnectionId, of_client: bool) -> Keys
pub fn Keys.from_secret(suite: Suite, secret: [u8]) -> Keys fails { Error }
pub fn Keys.next(k: Keys) -> Keys                                        // RFC 9001, 6: a new packet key, the same header key, held twice
pub fn Keys.wipe(move k: Keys)
pub fn Keys.unmask(k: Keys, packet: [u8], pn_at: u64, largest: Option<u64>, mut head: Bytes) -> Bare fails { Error }
pub struct Bare { pn: u64, pn_len: u64, first: u8 }                      // `head` gets the header without its mask
pub fn Keys.open(k: Keys, path: u32, pn: u64, head: [u8], sealed: [u8], mut plain: Bytes) fails { Error }
pub fn Keys.seal(k: Keys, path: u32, pn: u64, pn_len: u64, head_at: u64, a: [u8], b: [u8], c: [u8], mut out: Bytes)
```

`seal` is the one that has to be fast. The header is in `out` from `head_at` on. It appends the sealed `a + b + c` and the tag, fills in a long header's length, and masks the header. `a` is frames and the head of a STREAM frame, `b` is the stream's bytes where the app's data already lies, `c` is what follows. So the app's bytes are read once, by the cipher, and written once, into the burst. `std.crypto`'s `seal_spans` has this shape.

When `a + b + c` is too short for the peer to take its sample, `seal` puts PADDING before `a`, never behind, so a STREAM frame without a length stays right.

`Suite.confidentiality_limit()` and `.integrity_limit()` are the numbers of RFC 9001, 6.6.

`parse_packet_header` gives a Version Negotiation packet's versions at `token_at` and `token_len`. A version it does not know has the kind `.Unknown` and both ids, so that it can be answered. An id longer than 20 bytes fails with `Unsupported`.

`path` goes into the nonce as draft-ietf-quic-multipath says; for path 0 the nonce is RFC 9001's. `open` and `unmask` are two steps because the key phase, which chooses the key, is under the mask.

```blood
// Frames
pub enum Frame { ... }                                                   // Copy; all of RFC 9000 and 9221, and those below
pub fn next_frame(plain: [u8], mut at: u64) -> Option<Frame> fails { Error }   // None at the end; a run of PADDING is one step
pub fn take_ack_ranges(plain: [u8], ack: AckFrame, mut ranges: Vec<u64>) fails { Error }
    // high, low, high, low, ... from the largest down, both inclusive
pub fn put_ack(mut out: Bytes, path: Option<u32>, ranges: [u64], delay: u64, ecn: Option<Ecn>, room: u64) -> bool
    // as many ranges as fit; false when not one does. Ecn { ect0, ect1, ce }
pub fn frame_type(plain: [u8], at: u64) -> u64                           // after next_frame failed: `at` is still at that frame
pub fn Frame.is_ack_eliciting(f: Frame) -> bool
pub fn Frame.is_probing(f: Frame) -> bool                                // RFC 9000, 9.1
pub fn Frame.allowed_in(f: Frame, kind: PacketKind) -> bool              // RFC 9000, table 3; multipath's only in 1-RTT
pub fn put_stream_head(mut out: Bytes, id: StreamId, offset: u64, len: Option<u64>, fin: bool)
pub fn stream_head_len(id: StreamId, offset: u64, len: Option<u64>) -> u64
pub fn put_frame(mut out: Bytes, f: Frame)                               // all without a body of data
pub fn put_crypto(...), put_datagram(...), put_close(...), put_close_by_app(...), put_new_token(...)

// The rest of the handshake's bytes
pub struct Params { ... }                                                // transport parameters, defaults as in RFC 9000, 18.2
pub fn Params.decode(src: [u8], from_server: bool) -> Params fails { Error }
pub fn Params.encode(p: Params, mut out: Bytes)
pub fn put_retry(mut out: Bytes, original_dcid, dcid, scid, token: [u8])
pub fn retry_is_genuine(packet: [u8], original_dcid: ConnectionId) -> bool
pub fn put_version_negotiation(mut out: Bytes, dcid: ConnectionId, scid: ConnectionId, versions: [u32], random: u8)
```

Beyond the RFCs, as iroh 1.7.0 puts them on the wire. The numbers are from noq-proto 1.7.0, its QUIC:

| What | Numbers |
|---|---|
| Multipath: PATH_ACK, with ECN | `0x3e`, `0x3f` |
| PATH_ABANDON, PATH_STATUS_BACKUP, PATH_STATUS_AVAILABLE, PATH_NEW_CONNECTION_ID, PATH_RETIRE_CONNECTION_ID, MAX_PATH_ID, PATHS_BLOCKED, PATH_CIDS_BLOCKED | `0x3e75` to `0x3e7c`, in this order |
| Address discovery: OBSERVED_ADDRESS for IPv4, IPv6 | `0x9f81a6`, `0x9f81a7` |
| NAT traversal: ADD_ADDRESS and REACH_OUT, each for IPv4 and IPv6, REMOVE_ADDRESS | `0x3d7f90` to `0x3d7f94` |
| ACK_FREQUENCY, IMMEDIATE_ACK | `0xaf`, `0x1f`: never sent, refused when received |
| Transport parameters: initial_max_path_id, observed address, NAT traversal, min_ack_delay, grease_quic_bit, max_datagram_frame_size | `0x3e`, `0x9f81a176`, `0x3d7f91120401`, `0xff04de1b`, `0x2ab2`, `0x20` |

min_ack_delay is in microseconds. The address discovery role is 0 for sending, 1 for receiving, 2 for both. The NAT traversal parameter is one plain byte, 1 to 255, not a varint.

An unknown transport parameter is skipped. An unknown frame fails with `Malformed`.

## What bquic.recovery offers

`std.u64.MAX` as a time means never, sizes are bytes.

One `Path` for each path. It holds the packet number spaces, round trip, loss, probe timeout, congestion control, pacer, ECN and the search for the packet length. Paths other than 0 use only `.App`. When path 0 migrates, `moved` says so: packet numbers go on, everything measured starts anew.

```blood
pub enum Space { Initial, Handshake, App }
pub enum Congestion { Bbr, Cubic }
pub enum Ecn { NotEct, Ect0, Ect1, Ce }
pub struct Range { first: u64, last: u64 }               // both inclusive
pub struct Counts { ect0: u64, ect1: u64, ce: u64 }

// Receiving: one for each space of each path
pub fn Received.new(max_ack_delay: u64) -> Received
pub fn Received.on_packet(mut r, pn: u64, eliciting: bool, ecn: Ecn, now: u64) -> bool   // after decryption; false: seen before or too old
pub fn Received.ack_at(r) -> u64                         // when an ACK is owed
pub fn Received.ranges(r) -> [Range]                     // largest first, at most 64
pub fn Received.largest(r) -> Option<u64>
pub fn Received.delay(r, now: u64) -> u64
pub fn Received.counts(r) -> Option<Counts>
pub fn Received.on_ack_sent(mut r, now: u64)
pub fn Received.round_trip(mut r, smoothed: u64)          // when it changed: an ACK goes after an eighth of it at the latest
pub fn Received.forget(mut r, up_to: u64)                // the peer has our ACK up to there

// Sending
pub struct Config { client: bool, congestion: Congestion, packet: u64, packet_most: u64, rtt: u64, seed: u64 }
    // rtt: the round trip until one is measured, 333 ms unless set
pub fn Path.new(config: Config, now: u64) -> Path
pub enum How { Bulk, Urgent, Probe }
pub enum Verdict { Now, At(u64), Full }                  // Full: only an ACK helps
pub fn Path.may_send(p, bytes: u64, how: How, now: u64) -> Verdict
    // not asked for packets of only ACK, PADDING or CONNECTION_CLOSE
pub struct Packet { pn: u64, bytes: u64, eliciting: bool, in_flight: bool, mtu_probe: bool }
pub fn Path.on_sent(mut p, space: Space, packet: Packet, now: u64)
    // numbers only rise; one left out is remembered, and an ACK for it is a Violation
pub fn Path.on_ack(mut p, space: Space, ranges: [Range], delay: u64, ecn: Option<Counts>, now: u64, mut news: News) fails { Violation }
pub fn Path.timer(p) -> u64
pub fn Path.on_timer(mut p, now: u64, mut news: News)
pub struct News { space: Space, acked: Vec<u64>, lost: Vec<u64>, probe: Option<Space>, persistent: bool }
pub fn Path.idle(mut p, now: u64)                        // there was room and nothing to send
pub fn Path.held_back(mut p, now: u64)                   // there was room, and only the peer's flow control holds data back
pub fn Path.discard(mut p, space: Space, now: u64)
pub fn Path.confirmed(mut p)
pub fn Path.peer_validated(mut p)
pub fn Path.peer_ack_delay(mut p, max: u64)
pub fn Path.amplification_blocked(mut p, blocked: bool, now: u64)
pub fn Path.moved(mut p, now: u64)
pub fn Path.pto(p) -> u64                                // without backoff
pub fn Path.packet_size(p) -> u64
pub fn Path.packet_probe(p, now: u64) -> Option<u64>     // send one this long, padded, `mtu_probe: true`
pub fn Path.peer_max_payload(mut p, bytes: u64)
pub fn Path.ecn(p) -> Ecn                                // what to mark packets with
pub fn Path.stats(p) -> Stats
pub fn ack_delay_ns(raw: u64, exponent: u64) -> u64      // saturates: `raw` is the peer's
```

- `bquic` keeps what each packet number carried, clears `News` before each call and sends again what was lost. A number can be in `lost` and in `acked` later: it was only late.
- `Violation` closes the connection with PROTOCOL_VIOLATION.
- After `news.probe` one or two eliciting packets go out in that space with `How.Probe`, PING if there is nothing else.
- **A key beside a stream.** Bulk stops a little before the window and the pacer do; the last piece is for `How.Urgent`. A stream is urgent when all it has waiting fits in one packet and another one has more. When `.Bulk` is not `Now`, a packet holds only urgent streams and is not filled up. `bquic` does the same with the connection's flow control: bulk leaves the last 16 KiB of MAX_DATA to urgent streams.
- We do not send min_ack_delay, so a peer never sends ACK_FREQUENCY, and nothing here is about it.

## Who decides what else

| Question | Package |
|---|---|
| Anti-amplification, path validation | `bquic` |
| Which key phase a packet has, when old keys go | `bquic`; making and using them: `wire` |
| AEAD limits (RFC 9001, 6.6) | `wire` names the numbers, `bquic` counts |
| Persistent congestion, spurious loss, pacing, slow start, packet length search, ECN validation | `recovery` |
| Reading and setting the ECN bits of a UDP packet | `bquic` |
