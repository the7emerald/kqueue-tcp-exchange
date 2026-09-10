# COL334 Assignment 2 

## Language and toolchain

- **Language:** C++17.
- **Compiler:** any C++17 compiler reachable as `c++` (the Makefile uses
  `CXX = c++`; override with e.g. `make CXX=g++`). Developed and tested with
  Clang on FreeBSD.
- **Platform:** the Exchange Server and the bonus client use `kqueue(2)`, so
  they build and run on **FreeBSD/macOS**. The Trader and Market-Data clients
  use `poll(2)` and build on any POSIX system.
- No external libraries; only the C++ standard library and POSIX sockets.

## Directory layout

```
server/run-server            launcher for the Exchange Server
server/exchange_server       Exchange Server binary (built by make)
client/run-trader            launcher for the Trader Client
client/run-market-data       launcher for the Market-Data Client
client/run-bonus             launcher for the bonus scalability client
client/trader_client         Trader Client binary (built by make)
client/market_data_client    Market-Data Client binary (built by make)
client/bonus_client          bonus scalability client binary (built by make)
src/server/                  Exchange Server sources
src/client/                  client sources
src/experiment.py            provided experiment driver
src/bonus_measure.sh         helper used for the bonus measurements
Makefile
BONUS.md                     bonus setup, measurement procedure and findings
report.pdf
```

Each `run-*` launcher is a small shell script; the binary next to it is what
actually runs. The launchers are the intended entry points.

## Build

From the root of the submission:

```sh
make   
```

Individual targets:

```sh
make server
make trader
make market-data
make bonus
make clean
```

Running `make` by hand is optional: each `run-*` launcher first runs `make` for
its own target (build output goes to stderr) and then `exec`s the binary, so a
launcher works on a freshly unpacked tree. If `make` is unavailable but the
binary is already built, the launcher still starts it.

## Running

### Exchange Server

```sh
./server/run-server <host> <port>
```

Example:

```sh
./server/run-server 127.0.0.1 5000
```

Both arguments are optional; omitting them falls back to `127.0.0.1` and port
`5000`. The launcher `exec`s the server, so the launcher process *becomes* the
server process and stays alive for as long as the server runs. Because of that
the running process is named `exchange_server`, which is what `pkill`/`pgrep`
should match. Stop it with Ctrl-C.

### Trader Client

```sh
./client/run-trader <host> <port> <username>
```

Example:

```sh
./client/run-trader 127.0.0.1 5000 alice
```

If a username is given, the client sends `LOGIN <username>\n` on connect.
Afterwards it reads commands (`BUY`, `SELL`, `CANCEL`, `QUIT`) from stdin.

### Market-Data Client

```sh
./client/run-market-data <host> <port> <instrument>
```

Example:

```sh
./client/run-market-data 127.0.0.1 5000 JNST
```

If an instrument is given, the client sends `SUBSCRIBE <instrument>\n` on
connect, then prints every `TRADE` notification it receives. Further
`SUBSCRIBE` / `UNSUBSCRIBE` / `QUIT` commands can be typed on stdin. Supported
instruments are `JNST` and `IMCT`.

### Typing commands in the clients

In both clients, each line you type is sent as one protocol message, terminated
with the newline delimiter. Ctrl-D closes the connection.

## Configuration

No configuration files or environment variables are required. Everything is
passed on the command line, the defaults are `127.0.0.1` and port `5000` for
every program.

## Bonus


```sh
./client/run-bonus <count> [host] [port] [src-ip,src-ip,...]
```

The optional source-IP list lets the client spread its connections over several
local addresses, which is needed to get past the ~64k ephemeral-port limit of a
single source address.

### One-time host setup (FreeBSD)

```sh
echo 'kern.ipc.maxsockets="300000"' >> /boot/loader.conf

cat >> /etc/sysctl.conf <<'EOF'
kern.maxfiles=500000
kern.maxfilesperproc=200000
kern.ipc.soacceptqueue=8192
kern.ipc.nmbclusters=400000
EOF

cat >> /etc/rc.conf <<'EOF'
ifconfig_lo0_alias0="inet 127.0.0.2 netmask 0xffffffff"
ifconfig_lo0_alias1="inet 127.0.0.3 netmask 0xffffffff"
ifconfig_lo0_alias2="inet 127.0.0.4 netmask 0xffffffff"
EOF

reboot
```

Verify after the reboot:

```sh
sysctl kern.ipc.maxsockets      # expect 300000
sysctl kern.maxfiles            # expect 500000
sysctl kern.maxfilesperproc     # expect 200000
ifconfig lo0 | grep inet        # expect 127.0.0.1 .2 .3 .4
ulimit -n                       # expect >= 200000
```

### Taking a data point

Make the helper executable:

```sh
chmod +x src/bonus_measure.sh
```

Pane 1 — server:

```sh
pkill -f exchange_server
./server/run-server 127.0.0.1 5000 > /tmp/server.log 2>&1 &
```

Pane 2 — client, which holds the connections open until Ctrl-C:

```sh
./client/run-bonus 10000 127.0.0.1 5000 127.0.0.2,127.0.0.3,127.0.0.4
# wait for:  Established 10000 / 10000
```

Pane 1 — measure:

```sh
./src/bonus_measure.sh 10000 | tee -a /tmp/bonus_results.txt
```

Then Ctrl-C the client and wait for the sockets to drain before the next N:

```sh
netstat -an -p tcp | grep -c ESTABLISHED    # back to baseline
netstat -an -p tcp | grep -c TIME_WAIT      # near 0
```

Repeat for each connection count.
