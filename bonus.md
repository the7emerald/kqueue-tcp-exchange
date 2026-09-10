# Bonus — Connection Scalability and I/O Design


## 2. One-time setup

```bash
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
```

```bash
reboot
```


## 3. Verify setup after reboot

```bash
sysctl kern.ipc.maxsockets      # expect 300000
sysctl kern.maxfiles            # expect 500000
sysctl kern.maxfilesperproc     # expect 200000
ifconfig lo0 | grep inet        # expect 127.0.0.1 .2 .3 .4
ulimit -n                       # expect >= 200000
```

## 4. Build

```bash
cd ~harit07/col334-a2
make clean && make
chmod +x bonus_measure.sh
```

---

## 5. Start the server (pane 1)

```bash
pkill -f run-server

./server/run-server 127.0.0.1 5000 > /tmp/server.log 2>&1 &

```

## 7. One data point (repeat for each N)

**Pane 2 — client.** Holds the connections open until Ctrl-C:

```bash
./client/run-bonus 10000 127.0.0.1 5000 127.0.0.2,127.0.0.3,127.0.0.4
# wait for:  Established 10000 / 10000
```

**Pane 1 — measure:**

```bash
./bonus_measure.sh 10000 | tee -a /tmp/bonus_results.txt
```

Then Ctrl-C the client and **wait for cleanup before the next N**:

```bash
netstat -an -p tcp | grep -c ESTABLISHED    # back to baseline
netstat -an -p tcp | grep -c TIME_WAIT      # near 0
```