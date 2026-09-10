#!/bin/sh
# Usage: ./bonus_measure.sh <label>       e.g.  ./bonus_measure.sh 10000

# Identify the server by the socket it is listening on rather than by process
# name: the run-* launcher exec()s the real binary, so the name on the command
# line is not what you typed, and it changes whenever the binary is renamed.
SPID=$(sockstat -4 -l | awk '$6 ~ /[:.]5000$/ {print $3; exit}')
if [ -z "$SPID" ]; then
    SPID=$(pgrep -f 'exchange_server' | head -1)
fi
if [ -z "$SPID" ]; then
    echo "server not running (nothing listening on port 5000)"
    exit 1
fi

echo "=================== $1 ==================="
echo "time               : $(date +%T)"
echo "server conns       : $(netstat -an -p tcp | grep ESTABLISHED | awk '$4 ~ /\.5000$/' | wc -l | tr -d ' ')"
echo "server RSS (KB)    : $(ps -o rss= -p $SPID | tr -d ' ')"
echo "server VSZ (KB)    : $(ps -o vsz= -p $SPID | tr -d ' ')"
echo "server CPU (%)     : $(ps -o %cpu= -p $SPID | tr -d ' ')"
echo "server open fds    : $(procstat -f $SPID | tail -n +2 | wc -l | tr -d ' ')"
echo "system open fds    : $(sysctl -n kern.openfiles) / $(sysctl -n kern.maxfiles)"
echo "maxsockbuf (bytes) : $(sysctl -n kern.ipc.maxsockbuf)"
echo "socket buffers     :"
netstat -m | grep -E 'mbuf clusters|mbufs in use|denied'
echo
