# Event-Driven TCP Exchange Server

A C++17 exchange simulation built around a single-threaded `kqueue()` event
loop. Trader clients submit and cancel orders; market-data clients subscribe
to trade notifications. Developed by Harit Mangal and Ishir Gupta for IIT Delhi's
COL334 computer networks course.

The server reconstructs newline-delimited messages from TCP byte streams and
uses per-client outbound buffers with nonblocking sends. Shared exchange state
is handled in one event loop, without locks.

## Requirements and setup

- **FreeBSD or macOS** for the server and connection-load client (`kqueue`,
  `<sys/event.h>`).
- A C++17 compiler and Make. No external C++ libraries are required.
- Python 3.9+ for the experiment harness.
- The interactive trader and market-data clients also build on Linux/POSIX
  systems using `poll()`; the complete project does not build natively on Linux.

```sh
git clone https://github.com/the7emerald/kqueue-tcp-exchange.git
cd kqueue-tcp-exchange
make
```

Individual targets are `make server`, `make trader`, `make market-data`, and
`make bonus`. Override the compiler with `make CXX=clang++`; remove binaries
with `make clean`. Run `make trader market-data` for the Linux-compatible clients.

The `run-*` scripts build their target before launching it. If building fails,
they can fall back to an existing executable. Use an explicit successful `make`
when checking that a binary reflects current sources.

## Usage

Run the server, a subscriber, and two traders in separate terminals:

```sh
./server/run-server 127.0.0.1 5000
./client/run-market-data 127.0.0.1 5000 JNST
./client/run-trader 127.0.0.1 5000 alice
./client/run-trader 127.0.0.1 5000 bob
```

In Alice's terminal, enter `BUY JNST 10 238`. In Bob's terminal, enter
`SELL JNST 10 238`. The traders receive fill notifications and the subscriber
receives `TRADE JNST 10 238`. Each command must end with a newline. Stop the
server with Ctrl-C; send `QUIT` to close a client connection.

All programs default to IPv4 address `127.0.0.1` and port `5000`. The trader's
optional third argument sends `LOGIN` on connection; the market-data client's
optional third argument sends `SUBSCRIBE`. Without it, type that command first.
No configuration files or environment variables are needed.

## Protocol and matching

Commands are case-sensitive text lines. Supported instruments are `JNST` and
`IMCT`; quantity and price are positive integers.

| Client | Commands |
| --- | --- |
| Trader | `LOGIN <username>`, `BUY <instrument> <quantity> <price>`, `SELL <instrument> <quantity> <price>`, `CANCEL <order-id>`, `QUIT` |
| Market data | `SUBSCRIBE <instrument>`, `UNSUBSCRIBE <instrument>`, `QUIT` |

Usernames contain letters, digits, or underscores and must be unique among
connected traders. A connection selects its role by logging in or subscribing.
Replies include `OK`, `ERROR <detail>`, `ORDER_ACCEPTED <id>`,
`ORDER_CANCELLED <id>`, and `BOUGHT` / `SOLD` / `TRADE` followed by
`<instrument> <quantity> <price>`.

Orders match only against the **same price**, in FIFO order within that price
level; this is not a price-crossing limit order book. Unfilled quantities rest
in memory. Only the order owner can cancel an order. Orders remain in the book
after their trader disconnects; there is no persistence across server restarts.

## Experiments and documentation

On FreeBSD/macOS, build first, then run an experiment from the repository root:

```sh
make
python3 tools/experiment.py 4
```

The existing harness provides eight observational experiments covering socket
states, message fragmentation, idle clients, FIN/RST, slow receivers, and client
disconnection. Some wait for Ctrl-C so you can inspect sockets or packet traces;
they are not an automated assertion-based test suite. See
[the experiment guide](docs/experiments.md) for details.

- [Report (PDF)](docs/report.pdf): rendered from the original LaTeX report.
  Nine referenced screenshots were unavailable and are explicitly marked in
  the PDF. LaTeX source is excluded from this repository.
- [Scalability procedure and findings](docs/scalability.md).
- [Raw historical measurements](docs/results/idle-connections.txt): up to
  70,000 **idle** loopback connections on the original tuned FreeBSD VM.
  These results do not establish active-client capacity or throughput.

## Project status and limitations

This exchange prototype retains its original Git history and contributor attribution. It is not a production trading system.
The protocol is plaintext; `LOGIN` selects a username without authentication.
State is in memory, input buffers have no explicit size limit, and verbose logs
include received messages. Outbound queues are capped at 1 MiB per client;
messages appended beyond the cap are discarded at a newline boundary, so slow
clients can lose notifications. There is no replay or delivery guarantee.

The publication checks on Linux cover both portable client builds, compilation
of the platform-independent server modules, shell/Python syntax, and PDF output.
A socket-pair smoke check also covered framing, matching, cancellation, validation,
and subscriber broadcasts with address/undefined-behavior sanitizers enabled.
Native `kqueue` builds and the TCP experiments still require a FreeBSD/macOS
host; they have not been rerun for publication. The 70,000-connection experiment
is manual and has not been rerun either.

## Layout

```text
src/server/                 event loop, protocol, parsing, and order books
src/client/                 interactive clients and connection-load generator
server/run-server           server launcher; binary is built alongside it
client/run-*                client launchers; binaries are built alongside them
tools/experiment.py         original eight-experiment TCP harness
tools/bonus_measure.sh      FreeBSD resource measurement helper (port 5000)
docs/                       report, experiment notes, and historical results
Makefile                    C++17 build targets
```
