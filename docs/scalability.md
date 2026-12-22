# Connection scalability experiments

Goal: hold **70,000 simultaneous idle TCP connections** to the Exchange Server, and
record resource usage at 10k / 20k / 30k / 40k / 50k / 60k / 70k.

The original measurements were taken on a FreeBSD VM. The [raw results](results/idle-connections.txt) record 70,000 idle connections at 15,184 KB server RSS and 0.0% sampled CPU. These are historical observations, not a throughput benchmark or a fresh validation.

The host configuration commands below require root and modify persistent system settings. Use a dedicated FreeBSD test VM; adapt limits to its available memory. Run the server and clients without elevated privileges where possible.

---

## 1. Why the defaults don't work

Three separate limits block 70k, and each has to be raised for a different reason:

| Limit | Why it matters |
|---|---|
| `kern.ipc.maxsockets` | Both endpoints are on this box (loopback), so **every connection costs 2 sockets**. 70k connections needs ~140k sockets. Boot-time tunable — needs a reboot. |
| `kern.maxfiles` / `kern.maxfilesperproc` / `ulimit -n` | Server needs 70k fds, client needs another 70k. |
| Ephemeral ports | A connection is `(srcIP, srcPort, dstIP, dstPort)`. With one source IP against one server port, only `srcPort` varies — max ~65k, so **70k is impossible from `127.0.0.1` alone**. Fixed by adding loopback aliases. |

---

## 2. One-time setup

### 2a. Boot-time tunable (requires reboot)

```bash
echo 'kern.ipc.maxsockets="300000"' >> /boot/loader.conf
```

### 2b. Persistent sysctls

```bash
cat >> /etc/sysctl.conf <<'EOF'
kern.maxfiles=500000
kern.maxfilesperproc=200000
kern.ipc.soacceptqueue=8192
kern.ipc.nmbclusters=400000
EOF
```

These raise *capacity limits* only. Deliberately **not** changed:
`net.inet.tcp.sendspace`/`recvspace` (would shrink every connection's buffer
capacity, making the result an artifact of crippled connections),
`net.inet.ip.portrange` (unnecessary — 3 aliases already give ~166k tuples), and
`net.inet.tcp.msl` (a protocol-safety knob; shortening it only speeds up testing).
Leaving these at their defaults keeps the result general rather than specific to
idle connections. See section 9.

### 2c. Persistent loopback aliases

Each alias gives a fresh ~55k port space against port 5000.

```bash
cat >> /etc/rc.conf <<'EOF'
ifconfig_lo0_alias0="inet 127.0.0.2 netmask 0xffffffff"
ifconfig_lo0_alias1="inet 127.0.0.3 netmask 0xffffffff"
ifconfig_lo0_alias2="inet 127.0.0.4 netmask 0xffffffff"
EOF
```

### 2d. Reboot

```bash
reboot
```

---

## 3. Verify setup after reboot

```bash
sysctl kern.ipc.maxsockets      # expect 300000
sysctl kern.maxfiles            # expect 500000
sysctl kern.maxfilesperproc     # expect 200000
ifconfig lo0 | grep inet        # expect 127.0.0.1 .2 .3 .4
ulimit -n                       # expect >= 200000
```

If `ulimit -n` is low, raise it in **every shell** you use:

```bash
ulimit -n 200000
```

---

## 4. Build

```bash
cd kqueue-tcp-exchange
make clean && make
chmod +x tools/bonus_measure.sh
```

Confirm the binaries actually built — the `run-*` scripts are only launchers, and
they fall back to an existing executable if the build fails:

```bash
ls -l server/exchange_server client/bonus_client
```

---

## 5. Start the server (pane 1)

```bash
pkill -f exchange_server
sockstat -4 -l | grep 5000       # must print nothing

./server/run-server 127.0.0.1 5000 > /tmp/server.log 2>&1 &

procstat -l $(pgrep -f exchange_server) | grep -i openfiles   # confirm limit applied
```

Redirect to a file — the server logs a line per connection, and 70k lines to a
terminal will distort the CPU measurement.

---

## 6. Take a baseline

```bash
./tools/bonus_measure.sh 0 | tee -a /tmp/bonus_results.txt
```

---

## 7. One data point (repeat for each N)

**Pane 2 — client.** Holds the connections open until Ctrl-C:

```bash
./client/run-bonus 10000 127.0.0.1 5000 127.0.0.2,127.0.0.3,127.0.0.4
# wait for:  Established 10000 / 10000
```

**Pane 1 — measure:**

```bash
./tools/bonus_measure.sh 10000 | tee -a /tmp/bonus_results.txt
```

Then Ctrl-C the client and **wait for cleanup before the next N**:

```bash
netstat -an -p tcp | grep -c ESTABLISHED    # back to baseline
netstat -an -p tcp | grep -c TIME_WAIT      # near 0
```

Do not skip the `TIME_WAIT` wait. Killing the client makes it the active closer,
so all N source ports stay reserved for 2×MSL — about **60 seconds** at the
default MSL. Starting the next run early will fail for reasons unrelated to the
server.

Repeat for N = 10000, 20000, 30000, 40000, 50000, 60000, 70000.

---

## 8. What each measurement maps to

| Table column | Where it comes from |
|---|---|
| Idle connections | the N you passed to `run-bonus` |
| Server memory usage | `server RSS (KB)` — `ps -o rss=` |
| Server CPU usage | `server CPU (%)` — `ps -o %cpu=` |
| Open fds for server | `server open fds` — `procstat -f` |
| System-wide open fds | `system open fds` — `sysctl kern.openfiles` |
| Socket-buffer usage/limit | `netstat -m` (mbuf clusters in use / max) |
| Max connections established | what `run-bonus` reports as `Established X / N` |

---

## 9. Notes for the report

**CPU stays ~0% when idle.** Once the ramp finishes the server blocks in
`kevent()`; idle connections generate no events, so they cost memory and file
descriptors but no CPU. Cost scales with *activity*, not connection count — the
core advantage of the event-driven design over thread-per-client, where 70k idle
clients would still cost 70k thread stacks and scheduler pressure.

Non-zero CPU only appears *during* the connection ramp (measured 4.4% while
ramping to 50k, 0.0% once idle).

**Memory is ~180 bytes/connection in userspace.** Measured 3600 KB at 0 conns and
5396 KB at 10k. The kernel additionally holds ~1–2 KB per connection (inpcb +
tcpcb + socket) which does **not** appear in RSS.

**Socket-buffer usage stays flat.** mbuf clusters moved only 2048 → 2052 between
0 and 65k connections. Idle connections that never carry data don't allocate
socket-buffer mbufs at all — FreeBSD sets each socket's buffer *limit* at
creation but allocates mbufs lazily as data arrives.

**Tuning was limited to capacity, not per-connection behaviour.** Only
system-wide ceilings were raised (`kern.ipc.maxsockets`, `kern.maxfiles`,
`kern.maxfilesperproc`, `kern.ipc.nmbclusters`, `kern.ipc.soacceptqueue`) plus
loopback aliases, which are a protocol necessity rather than a tuning trick.
Per-connection socket buffers (`net.inet.tcp.sendspace`/`recvspace`) were left at
their defaults: shrinking them would have inflated the achievable connection
count by reducing what each connection is capable of, making the result specific
to idle connections. `net.inet.tcp.msl` was likewise left alone. The measurements describe this particular VM and workload; they do not establish a general maximum capacity.

**Honest caveat.** These figures are for *idle* connections. Because socket
buffers are allocated lazily, 70k connections actively carrying data would
consume substantially more kernel memory (up to `sendspace + recvspace` per
connection), so this result should not be read as "70k active clients fit in the
same footprint".

**What actually limits the maximum.** Before raising `kern.ipc.maxsockets`, the
run capped at **64,872 connections** with `socket: No buffer space available`
(`ENOBUFS`). The binding limit was *not* file descriptors (500k system-wide,
200k per process), *not* ephemeral ports (3 aliases gave ~166k tuples), and *not*
memory (14 MB RSS at 65k) — it was the kernel's global socket table, hit at
roughly **half** the expected connection count because a loopback test allocates
a socket for **both ends on the same machine**.

**Server-side code changes made for scalability.** The event loop originally
scanned every connected client twice per iteration (once to parse input buffers,
once to reconcile write-interest), which is O(n) per iteration and would have
made 70k connections O(n²) overall. It now tracks an `activeFds` list — the fds
touched in the current iteration, populated on `recv()`, on `EVFILT_WRITE`, and
inside `queueSend()` — so per-iteration work is proportional to *active* clients
rather than *total* clients. `eventList` was also raised from 64 to 1024 so each
`kevent()` call returns more events per syscall.
