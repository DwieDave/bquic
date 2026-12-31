# Changes

## 0.3.14, 31 December 2026

Take it if your lines lose packets and your connections send long ones only now and then, or datagrams beside a stream. No program has to change for it.

The figures are of one Mac, over UDP on loopback, with biroh above bquic and a line of 100 Mbit/s and 40 ms between the programs, unless they are said to be from our simulation. For times the median is given.

### Fixed

- **A stream no longer stands while shorter packets arrive beside it.** This is a weakness of 0.3.13 and before. When a path stops carrying long packets, bquic goes back to 1,200 bytes for a minute after a few losses in a row. A long packet that was still under way and arrives ends that sooner. But every packet above 1,200 bytes that arrived ended that row, whatever length had got lost. So where a path carried only 1,300 bytes from some moment on, a stream's packets of 1,452 all got lost, while datagrams of 1,250 beside it arrived and put the change off. With one every 20 ms the stream stood for 0.59 s with BBR and for 0.47 s with CUBIC, and in the longest of 60 rounds for 1.93 and 1.42 s. Now it is 0.07 and 0.11 s, and in the longest of 60 rounds 0.24 and 0.13. An arrival speaks for packets of its own length, or up to 7 bytes more.
- **Fewer connections go back to short packets by chance.** It took three losses in a row, and some counted that said nothing: those of packets that left before a long one that arrived. Now only what left later counts, and it takes four, as with noq. So many connections went back wrongly within 60 s:

  | lost in both directions | 2 % | 5 % | 10 % |
  |---|---|---|---|
  | a stream with BBR, of 44 | 0, before 14 | 0, before 39 | 0, before 44 |
  | a stream with CUBIC, of 44 | 0, before 3 | 0, before 3 | 6, before 15 |
  | 1,400 bytes every 50 ms and a key every 20 ms, of 40 | not measured | not measured | 2, before 24 |

  So with CUBIC at 10 % it is rarer and not gone, and only both runs together show that. In a stream the length came back within a second. With the messages it stayed away for the rest of the minute in 22 of the 24: they sent short packets for 27 % of the time, now for 2 %.

### Still behind

- **Behind 0.3.13**, as the price of the second point: where a path really stops carrying long packets and they are rare, bquic notices it 40 ms later. With those messages it took 0.164 s and not 0.122 without loss, 0.163 and not 0.124 at 2 %. It grows with the loss: in our simulation it was 0.265 s and not 0.200 at 10 %. With a stream alone it takes as long as before.
- Up to 7 bytes less count as the same length, since a key more or less in a packet makes that much. So where a path shrinks by 7 bytes or less, and packets of just the length it still carries go beside a stream, the stream can stand as before.

### How much a stream carries

With BBR it was behind once and level when measured again, so we take it for level:

- In 72 rounds of 60 s at 2, 5 and 10 % loss it carried more than with 0.3.13 in 39 and less in 33. A first look of 60 rounds had leaned down, more in 23 and less in 37.
- In 24 rounds of 14 s at 2 % loss it was behind: 75.7 MB and not 87.3, 13 % less compared round by round, less in 18. A copy of 0.3.13 beside it was 8.6 % behind 0.3.13 as well.
- So the same was measured in 120 rounds, each version as two files in random order, all four at once. It carried 1.1 % more than with 0.3.13, more in 62 and less in 58.
- In our simulation, with the same losses in both versions, the connections that never went back to short packets in 0.3.13 carried the same to the byte. Those that did carried 0.2 % more at 5 % loss and 0.5 % less at 10 %, where up to 1.2 % less cannot be ruled out.

With CUBIC it was level in every row, with nothing lost and at 2, 5 and 10 %. A key beside a stream came back as soon as before at 2 % loss, with both.

## 0.3.13, 31 December 2026

Take it if your connections have a second path, such as a relay, and send steadily, or if you send streams that never pause. No program has to change for it.

The figures are of one Mac, over UDP on loopback, with biroh 0.4.9 above bquic and a line that delays and loses packets between the programs. The median of each is given.

### Fixed

- **Whoever sends without a pause notices sooner that a path is dead.** The time after which a connection asks again began anew with every packet it sent, as RFC 9002 has it, so a program that sent every few milliseconds noticed late. Now, when an answer is overdue, the connection asks on its other paths, and once one of them answers, that time counts from the first packet without an answer. Where a path died and neither end was told, the next message came 0.19 s after that and not 1.52 with a message every 5 ms, 0.21 and not 5.0 with one every 20 ms, and 0.36 and not 5.0 with one every 100 ms. Where, besides, a router lets nobody in to whom nothing was sent, it was 0.49 s and not 1.76 every 5 ms, and 0.53 and not 5.72 every 20 ms. With one path nothing changes. [`status.md`](status.md) says where this leaves the RFC.
- **A stream that never pauses finds the longest packet, too.** The search for it waited for a moment without anything to send, so such a stream could stay at 1,200 bytes for good. On a line of 100 Mbit/s and 40 ms that loses 2 %, a stream with CUBIC reached 1,452 bytes in 12 connections of 12, with 0.3.12 in none, and carried 3.67 MB in 14 s, not 3.04. With BBR it was 20 of 20, not 15, but there the stream carried no more than before: 79.1 MB, and 0.3.12 79.3 and 74.3 in two runs. With BBR and a relay beside it was 24 of 24, not 19. On the same line without loss it took 0.15 s and not 0.38 with CUBIC, 0.14 and not 0.47 with BBR, and the stream carried as much as before. A key pressed beside the stream came back as soon as before, the slowest one too, also where packets may have 8,940 bytes. It goes ahead of a waiting stream only once 64 KiB have left on that path, so short streams and handshakes take as long as before. With datagrams that always wait beside a stream it still never begins.

### Still behind

- **Behind 0.3.12**, as the price of the first point above: small messages on a line that loses 30 %, with a relay beside it. With one every 20 ms bquic sends 1.085 packets for each and not 1.032, with one every 100 ms 1.89 and not 1.75. Every 100 ms the end that hears also answers 10 % more often, and 4 of 12 connections went over to the relay for a moment, before none. With one every 5 ms it is level, and at 2 and 10 % in every row. No message came later or got lost more often in any.
- **Behind iroh 1.7.0:** a stream with CUBIC on that line of 2 % carried 3.67 MB, one of iroh with CUBIC 4.26. Compared round by round bquic is 10 % behind; with 0.3.12 it was 26 %.

## 0.3.12, 30 December 2026

Take it if your streams may hold an amount that is no power of two (`initial_max_stream_data_bidi_local` and its like, `max_stream_window`) and memory counts for you. With the default of 4 MiB nothing changes. No program has to change for it.

### Changed

- **Memory:** a stream's buffer goes no further than what the stream may hold. It doubled until all had room, so a stream that may hold 1.25 MB took 2 MiB, and the smaller buffers before it stayed with the program as well. Now it goes to the limit at once where the next doubling would pass it. On a Mac, with 1.25 MB, a program that sends without a pause needed 4.7 MB at its peak and not 6.7. One that sends 600 KB or 1 MiB and then pauses needed 4.6 and not 4.4 or 4.3.
- **What a peer can make you hold:** a peer that sends a byte far ahead makes us take a buffer up to there. That was at most 2 bytes for each byte it may send and uses up. With a limit of 1.25 MB it is now up to 2.38, with one just below a power of two nearly 4, and with a power of two still 2. The bound for all of it is as before: the streams that may be open at once, times what one may hold.

## 0.3.11, 30 December 2026

Take it if you give programs to others, or if your clients look for direct paths and change their network. No program has to change for it, but build anew what you give to others.

### Changed

- **Direct paths:** a server that asks the addresses of a client counts them and no longer the rounds. A client that names two where the server keeps 32 used up its five rounds as fast as one that names all, and then waited up to 5 s for the next, such as when it changed its network soon after it connected. For a client that names all it may nothing changes, so a server sends to strangers at the pace it did. It helps where the called end has this version.

### Fixed

- **A program with bquic in it no longer names the folder it was built in.** Until now it held the full path of our `tls.c` in Blood's package cache, which is often below the home folder of whoever built it. Build anew what you give to others.

## 0.3.10, 30 December 2026

Take it when you move to Blood 0.0.28. In bquic itself nothing has changed since 0.3.8.

### Changed

- **bquic needs Blood 0.0.28** and is tested with that alone; until now it was 0.0.27. In your own project write 0.0.28 where your manifest names the toolchain, then run `blood pkg update`. If you come from a Blood before 0.0.27 and your manifest has a `Grant`, see 0.3.9 first. Blood's packages `crypto.openssl` and `tls.openssl` are gone with 0.0.28; bquic never used them and still brings its own OpenSSL. Whoever stays with Blood 0.0.27 stays with bquic 0.3.9.

## 0.3.9, 30 December 2026

Take it when you move to Blood 0.0.27. In bquic itself nothing has changed since 0.3.8.

### Changed

- **bquic needs Blood 0.0.27** and is tested with that alone; until now it was 0.0.23. If your own manifest has a `Grant`, first write a `source:` in it, such as `Grant { source: .Blood, .. }`: Blood 0.0.27 refuses one without it, and Blood 0.0.26 one with it. Then run `blood pkg update`. Whoever stays with an older Blood stays with bquic 0.3.8. In our measurements on a Mac with Apple silicon nothing became slower.

## 0.3.8, 30 December 2026

Take it if your server gives tickets, for they had no end, or if clients come back often and you want no 0-RTT. A server with many clients that come back should look at `limit_tickets`.

### New

- **`TransportConfig.resume`** gives tickets that shorten the next handshake and nothing else: no 0-RTT is offered, sent or taken unless `early_data` is on as well. Neither end proves its key or certificate again, so whoever turned somebody away since has to look at `peer_raw_key` or `peer_certs` each time. A ticket counts once. It is off by default, for a server learns from a ticket that a client without a name was there before. iroh's endpoints do the same by default, and it works in both directions with iroh 1.7.0.
- **`Connection.is_resumed`** tells at either end whether a ticket was taken, once the handshake is complete.
- **`ServerTlsCtx.limit_tickets`** sets how many tickets a server remembers and for how long.

### Changed

- **A server remembers 256 tickets**, those that end last, and not up to 20,480. Each takes about 1.5 KiB with raw keys, and strangers could fill that. With `early_data` a client gets two. A client whose ticket is forgotten makes a full handshake, without 0-RTT: if more of yours come back within two hours, raise it with `limit_tickets`.

### Fixed

- **Tickets end two hours after the client last proved its key or certificate**, also those for 0-RTT. Until now each connection with a ticket brought a new one for two hours more, so a client that came back in time never had to prove anything again, and nor had whoever stole its ticket.

## 0.3.7, 29 December 2026

Take it if your program looks by the clock whether its network changed. No program has to change for it.

### New

- **`network_news`** gives a socket that has something to read when an interface, an address or a route of the machine changes. A program that looked for that by the clock can wait for it instead. macOS, iOS and Linux have it; where the system gives none the answer is `.None`. What is in it is the system's own, so read it empty and look anew.

## 0.3.6, 29 December 2026

Take it if you call many peers with a raw key, or change a server's certificate while it runs. No program has to change for it.

### New

- **`RawKeyCtx`** is for clients with a raw key that call many peers. Make one for all calls; its `to` gives a `ClientTlsCtx` for one peer and the protocols of that call. Until now each call made OpenSSL's context anew. On loopback, 64 connections each in turns, a connection was up at the client after 1.04 ms in the median and not 1.19, and at the server after 1.32 and not 1.43. `ClientTlsCtx.with_raw_key` stays as it is, and costs what it did. A ticket for a raw key that a program saved with an older version no longer counts; that costs one full handshake.
- **`TlsPipe.export_keying_material`** gives 32 bytes that only the two ends of this TLS connection know, for a label and a context of your own (RFC 8446, section 7.5). Whoever signs them has proven its key for this connection without a question first. It fails until the handshake is over.
- **`live.Server.set_tls`** gives a server another `ServerTlsCtx` while it runs, such as for a new certificate. Whoever comes from then on gets it, and connections keep theirs, also those whose handshake is not complete. The old one's tickets no longer count, and lists that came by `add_revoked` have to be given to the new one.

## 0.3.5, 29 December 2026

Take it if you use `.Bbr` with a peer whose ACKs wait, such as noq. No program has to change for it.

### Mended

- **BBR:** the time that a peer waited with its ACK no longer counts as part of the line. When packets came alone for more than 10 s, as from keys, BBR took the line for longer than it is by that wait, and when a stream began it kept too much on the way at once. In our simulation of a line with a round trip of 0.3 ms and an ACK that waits 1 to 25 ms, a key in the first 200 ms of the stream then took 2.2 to 2.3 ms in the median and not 1.7. With the mend the simulation shows no difference any more. Between real programs one was left, see below. By its default noq lets a single packet wait 25 ms.

### Tried, and not in it

- **An ACK that waits up to 6 ms when one packet came alone,** for something to go with. It would save much: with keys alone three system calls for each in both programs and six in a relay between them, and 19 to 33 % of the instructions. But when a stream began beside the keys, a key was slower, with the mend above too: in the stream's first second the median went from 0.283 to 0.298 ms directly and from 0.490 to 0.555 ms over the relay, and the slowest hundredth from 0.458 to 0.525 ms directly. Measured on one Mac with `.Bbr` in 12 rounds, 10 or 11 of them worse. We do not know the reason yet. So an ACK leaves after an eighth of the round trip as before, and [`status.md`](status.md) has the rest.

## 0.3.4, 29 December 2026

Take it on macOS and iOS if you use `beside`; biroh does. No program has to change for it.

### Mended

- **macOS and iOS:** a socket from `beside` could end the whole program. Once it takes nothing more, because somebody shut it down for writing, the next packet sent on it raised SIGPIPE. Now that send fails like any other, and `send_on` says false. All versions before have it. Whether iOS shuts down the sockets of an app that sleeps, we have not seen.
- **Direct paths:** the first address that a round gets is asked at once. In 0.3.3 one that came after `reach_out` waited for the round's next turn, 33 ms at first and up to 2 s later on, also when that round had asked nobody yet. Later ones still wait for the turn, for the server is not to set the pace.

### Measured

- Nothing again: what a stream or a key press runs through is as in 0.3.3, so its numbers stand.

## 0.3.3, 29 December 2026

Take it if you use direct paths, that is `max_peer_addresses` above 0. No program has to change for it.

### New

- `own_addr` says at which address a socket is. `std.sys.Net` tells only the port. With a socket from `std.sys.dial_udp` a program learns from which of its addresses the system would send, without sending anything.

### Mended

- **Direct paths:** when the server's address reached the client only after `reach_out`, because packets were lost or the server learned it late, that round did not ask it, and no path was found until the application began another. Now it joins the round under way, as with noq, also when the client knew no address at all before.
- **Direct paths:** a server keeps its own pace when it asks the addresses of a client: five rounds at once, then one every 5 s. A round that comes sooner waits for its turn. For a client's application [`CONTRACT.md`](../pkg/bquic/CONTRACT.md) says how often to call `reach_out`.

### Measured

- Nothing again: what a stream or a key press runs through is as in 0.3.2, so its numbers stand.

## 0.3.2, 29 December 2026

### Look at your code

- More lists of revoked certificates are refused, also in `revoked_pem` and `client_revoked_pem`, so a program that started with 0.3.1 may fail with `InvalidConfig` at its start: two different lists by the same signer with the same date, and a list whose date lies ahead and that ends before an older one; with `unknown_signers_unchecked` also one that ends before an older one when only one of the two names its signer's key. `add_revoked` also refuses a list that is older than the one that counts; before, it took such a list, which then counted for nobody. The same list may come again.

### Mended

- When a newer list of revoked certificates ran out before an older one, the older one counted again, and whoever only the newer one names got in. Now the older one goes as soon as the newer one counts. Since 0.3.0.
- When long packets stopped arriving, bquic sent short ones for ten minutes before it tried long ones again. Now it is one minute, as with noq. `packet_size_black_hole_ms` changes it. Congestion can look like that, too.
- **BBR:** when for some round trips everything was lost but a short packet, BBR took that one for the speed of the line, and what it sent next waited for up to 1.7 s in our simulation. Now two packets go in every round trip, and it is 64 ms. The fault needs losses in blocks, as at a relay that is full. All versions before this one have it.

### New

- **Three choices that noq has too**, each off unless you ask for it: `ServerConfig.client_cert_unchecked` takes any certificate from a client and leaves it to your application, which then has to answer `PeerToCheck`. With lists of certificates that were taken back, `without_list_accepted` lets pass whom no list covers, and `issuers_not_looked_up` looks up only the peer's own certificate. [`CONTRACT.md`](../pkg/bquic/CONTRACT.md) says what each gives up.
- **Packets that the own socket does not take** were lost without a word. `Burst.send_told` says how many, with the system's number for why, and so do `live.Client.unsent` and `live.Server.unsent`, which count no goodbyes and none of the short answers to strangers; `send_error` has that number after `send_one` or `send_on`.
- `Connection.shown_certs` answers at a server too, and `live.Client` and `live.Server` have it.

### Measured

- Not behind 0.3.0 in any row but the one under Known, on one Mac on 29 December: with BBR over 40 s on three simulated lines, 20 pairs of runs on each; the instructions and cycles for a kilobyte, with BBR and CUBIC; and without a line between, 20 rounds with each. There BBR spreads widely: the medians were 410 MB/s against 492 of 0.3.0, and yet neither was ahead over the rounds, 8 to 11. So this shows no loss, and not that both are equally fast to the per cent. In 300 runs that said goodbye behind a full stream the other end was gone in time in every one.
- Beside iroh 1.7.0 with its default, CUBIC, our BBR on the same three lines: the median key press beside a stream came back sooner on all three, at 20 Mbit/s with a deep queue in 98 ms against 475. With a round trip of 100 ms the stream was 2.2 % ahead.

### Known

- With BBR a program that sends takes 0.1 MB more memory at its peak than with 0.3.0: 6.99 MB and not 6.91, more in 15 of 20 rounds, and in 11 of 12 before that. Where it receives, it was 0.1 MB more in those 12 rounds and level in the 20. Why is not found yet. With CUBIC it is level. 0.3.3 has the same code there.
- **BBR's stream is behind iroh's at 20 Mbit/s:** by 3 % where the queue is deep, 5 % in an hour when the Mac was busier, and by 1.8 % where it is short. That was so with 0.3.0 too.
- **Only with direct paths, that is with `max_peer_addresses` above 0; it is 0 by default:** a client could make a server send short packets to addresses of the client's choice, also inside the server's own network, and as often as it liked. The client had to finish the handshake first, and it did not learn what came back to the server. Mended in 0.3.3. All versions before that have it. Until you have 0.3.3, set `max_peer_addresses` to 0 on a server that strangers can call.

## 0.3.1, 29 December 2026

### New

- **iOS:** OpenSSL for the iPhone and its simulator is in the repository, from iOS 17.4 on, and [`examples/ios`](../examples/ios/run.sh) shows how an app links it. It ran in the simulator only, see [`status.md`](status.md). [`building.md`](building.md) says what is different there.

### Look at your code

- The headers of OpenSSL are in `pkg/bquic/native/include` for all systems, and no longer in `macos` and `linux`. That matters only to C of your own that reads them.

## 0.3.0, 29 December 2026

### Look at your code

- A `match` over events has a new case: `PeerToCheck`, from a connection and from `Server`. It comes only with `check_peer`.
- A file in PEM with a damaged block is refused, also when others in it are whole: certificates, roots, keys. Before, a block whose first line was damaged was passed over without a word, so that a root or a certificate of the chain was missing. Comments between blocks may stay, unless a line of theirs begins with a dash, has exactly five of them in a row, or is 64 characters or more of nothing but base64; a checksum in hexadecimal may stay. A block has to hold one thing and nothing after it.
- `tune` makes the system name the address that a packet came to only at a socket on 0.0.0.0 or [::]. At any other, `Burst.local` gives the `here` that you pass, so pass what the socket is bound to.
- **Closing waits.** `Client.close` and `Server.close` return when the other end has heard the goodbye. That takes a round trip, or three timeouts when nobody answers: some 100 ms on a fast line, a minute at the very most. `destroy` goes at once, now for `Server` too. After `Server.close_conn` the connection counts until the client has heard it. With a connection of your own, go on driving it after `close` while `is_closing`; do not ask `is_closed`, which is true at once. `send_one` says whether the socket took the packet.

### New

- **Certificates that were taken back:** `ClientConfig.revoked_pem` and `ServerConfig.client_revoked_pem` take lists (CRLs) in PEM. Whoever is on one is refused in the handshake. Everybody on the way to the root is looked up, but not the root itself, and whoever there is no list for is refused too, as with noq. Unlike noq, a list that has run out counts as none unless you give a newer one; noq takes it unless told otherwise. noq can also be told to look up only the peer's own certificate, or to let pass whom no list covers; bquic cannot. A server takes newer lists while it runs, with `add_revoked`; noq needs a new configuration for that. A file with anything damaged in it is refused, and so is a list that was not signed by one of the roots you gave; the server then goes on as before. Only full lists are taken: a delta list, an indirect one or one for some reasons only is refused when you give it, for OpenSSL would pass over it, and whoever is named there would get in by an older list. For lists by an authority between a root and the peer, put its certificate among the roots too, or set `unknown_signers_unchecked`, which takes them without a check. `revoked_lists` and `client_revoked_lists` say how many lists there have to be, so that a missing one is noticed.
- **The application's own check:** with `TransportConfig.check_peer` the handshake stops at `Event.PeerToCheck` until the application calls `accept_peer` or `refuse_peer`. The peer that is refused hears a TLS alert, `access_denied` unless you name another. noq calls a function of the application instead, and the handshake waits inside it. With bquic the connection goes on meanwhile, so the answer may come from a disk or another server, as long as `handshake_timeout_ms` and the idle timeout allow; after that both calls fail with `Timeout`. Three more differences: bquic asks again after a ticket, noq does not. A server can only check certificates that lead to its `client_ca_pem`, or raw keys. A client that wants to decide alone sets `InsecureSkipVerify` and reads `Connection.shown_certs`, also new.

### Mended

- A client that had sent something and waited for the server to confirm the handshake asked again about every round trip, for as long as the server took. In our simulation, with a round trip of 10 ms, it sent 478 packets in 5 s. Now it waits twice as long each time, up to two seconds: 20 packets in 8 s. All versions before this one have the fault. Where packets are lost and the client's own application takes time over its check, a handshake can in turn end later than before, by up to 0.7 s in our simulation with four of ten packets lost.
- A goodbye was sent once, and nobody asked whether the socket took it. When it was lost, the other end waited until its idle time was over, 30 s as a rule. Now the connection says it again after each timeout, three times in all, until it is answered. All versions before this one have the fault.
- A handshake could still end well after `handshake_timeout_ms`: when a program had been stopped for longer than that and then read what had come before it asked the clock. Keys and certificates were checked all the same. All versions before this one have the fault.
- Packets that came before their keys were acknowledged as if they had just arrived. The time they waited then counted as part of the round trip at the sender. Since 0.1.0.

### Faster

- Packets cost a little less work: those that go out are not read a second time to count their frames, and `tune(fd, false)` spares a client on 0.0.0.0 or [::] the question at which address each packet came. For a key press alone we counted about 2 % fewer instructions at each end. 0.2.0 had added about 5.5 %. About two thirds of that remain, spread over many steps.

### Measured

- Level with 0.2.1 in every row, on a busy Mac on 29 December, over 40 s, 20 pairs of runs on each of two simulated lines, both with CUBIC ([`pairs-bquic-0.3.0.json`](bench/pairs-bquic-0.3.0.json)). Beside iroh 1.7.0, with a round trip of 100 ms: a stream 3.6 % ahead, the median key press level, and for the slowest one no verdict, for it swings too much. At 20 Mbit/s with a deep queue: the median key press 2.7 % and the slowest 6.6 % sooner, the stream level. Without a line between, 20 rounds in turns, it is level with 0.2.1 too. BBR was not measured again. In 600 runs that said goodbye behind a full stream, 300 of each version, the other end was gone in time in every one, with 0.2.1 as well, so this shows no harm, and not the mend above.

## 0.2.1, 27 December 2026

No program has to change for it.

### Mended

- When a program was stopped for a few seconds while its clock went on, as a virtual machine or an app in the background may be, the connection took that time for a round trip. A lost key press then came back after 5 to 9 s, and a megabyte from there took up to 9. Now it goes on as if there had been no stop. If the stop was as long as the idle timeout, the connection ends at once; before, that took up to 65 s when an old packet was read first. Since 0.1.0. A Mac or a Linux machine that sleeps was never hit: the clock stands still there too.
- When nothing came on any path for `path_idle_ms`, the oldest was given up first, even if the newer one had never worked in both directions. The connection was then left with a path that leads nowhere, and ended. Now a path that has worked goes only when another one has worked too. Since 0.1.0.

### Faster

- BBR finds back to the rate of the line after its sender was woken late, as happens on a busy machine, and spends less time on an empty line when it looks for the shortest round trip. Measured with the released version on such a machine, 27 December, over 40 s, 20 pairs of runs ([`pairs-bquic-0.2.1.json`](bench/pairs-bquic-0.2.1.json)): with a round trip of 100 ms a stream was 10 % faster than with 0.2.0 and is now 2 % ahead of iroh 1.7.0. Where the queue is deep it was 1 % faster, and is 2.5 % behind iroh; where the queue is short it was level, and is 2 % behind. A key pressed beside the stream comes back sooner than with iroh on all three in the median, but 7 ms later than with 0.2.0 where the queue is deep, and perhaps 4 ms where it is short. The slowest key at 100 ms was 30 ms later than with 0.2.0 in 15 of the 20 pairs, and sooner in 12 of 20 in the earlier run named below. The default is still CUBIC. (This page at the tag v0.2.1 quotes an earlier run, of the same BBR before the release: 14 % at 100 ms and level with iroh, 7 % behind iroh where the queue is deep.)

## 0.2.0, 27 December 2026

Most of what noq 1.7.0 gives its applications and bquic did not. What is still missing is in [`status.md`](status.md). All that 0.1.2 mended is in it.

### Look at your code

- A `match` over events or settings has new cases: `HandshakeConfirmed` and `StreamsAvailable` from a connection, `Called` from `Server` (only with `hold_callers`), `CongestionControl.Reno`.
- `Server.bind` also needs `std.sys.Clock`.
- With sockets of your own, ask `Burst.is_full` whether there may be more to receive, not `len`: on Linux one `receive` can bring over a thousand packets.
- A client takes nothing from an address of the server that it does not know. If yours sends its first packets to several addresses at once, name the one that answered with `Connection.answered_from`.
- After the peer's goodbye, `write_packet` has one packet more to send: the answer. Whoever closed is done after one round trip instead of three timeouts.
- A second path to an address that is known already ends with `PathClosed` when nobody answers there. Before, no event came if paths had no idle time.
- From 256 unfinished handshakes on, `Server` sends new callers a Retry (`ServerConfig.retry_above`).

### New

- **Callers:** a server can look at whoever calls before there is a connection, and accept, refuse, ignore or send a Retry (`Caller`, `ServerConfig.hold_callers`). Clients that come back can bring a token and skip the Retry.
- **Certificates of clients:** a server can ask for them, and `peer_certs` gives what the other side has proven.
- **Networks that change:** `Connection.network_changed` replaces the paths that lead nowhere. `set_max_paths` raises their number while connected. The longest packet is searched for on every path, not only on the main one.
- **Addresses:** a server on 0.0.0.0 or [::] answers from the address that was called, and it can name one where it would rather be called.
- **Connection ids** can be replaced after a time, and a client with a socket of its own can do without.
- **Settings:** when a packet counts as lost, how the longest packet is searched for, a top rate for the whole connection, how often the peer acknowledges, packets of one length, the spin bit, Reno.
- **To look inside:** a qlog, frames by kind, losses that were none, black holes, and with BBR the rate of delivery.

### Mended

- After a long gap in the line a connection goes on within about two seconds. Before, it could take as long again as the gap.
- A server that has heard only an ACK from a client's new address can ask there more than once. In 0.1.2 one lost packet was enough for it to go back to the old address, and a client that only listens and has no keep-alive then got nothing more. It can still happen when that ACK itself is lost: on a line that may lose packets, give such a client a keep-alive.
- 0-RTT that nobody answered could fill the window, so that the handshake's last message did not leave.
- On Linux an IPv4 packet lost its ECN mark at a socket for both families.
- An end that only receives keeps its ACKs short on a line with losses.

### Faster

- On Linux packets that are alike go out and come in as one piece, where the system allows it.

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
