#!/bin/sh
# Usage: ./bonus_measure.sh <label>       e.g.  ./bonus_measure.sh 10000

SPID=$(pgrep -f 'exchange_server' | head -1)
if [ -z "$SPID" ]; then
    echo "server not running"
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
