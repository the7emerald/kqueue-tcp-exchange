# TCP experiments

Build with `make` on FreeBSD or macOS, then run
`python3 tools/experiment.py <number>` from the repository root. Each experiment
starts its own server on `127.0.0.1:5000` and closes it during cleanup. Stop any
manually started server on that port first.

| Number | Observation | Completion |
| --- | --- | --- |
| 1 | Listening versus established sockets | Ctrl-C |
| 2 | TCP connection establishment and orderly close | About 25 seconds |
| 3 | One login command split over several TCP writes | Ctrl-C |
| 4 | A complete login while another client holds an incomplete line | Ctrl-C |
| 5 | Five connected clients, only three sending data | About 17 seconds |
| 6 | Orderly FIN versus abortive RST close | About 25 seconds |
| 7 | Trading traffic with a subscriber that does not read | Traffic generation, then 15 seconds |
| 8 | Market-data process termination during trading | Traffic generation, then 15 seconds |

These are observational exercises. Review server output and, where relevant,
socket states or packet captures; a zero exit status alone does not establish
protocol correctness or prove that backpressure was reached. Experiment 7's
5,000 small trade notifications may fit inside kernel socket buffers.

On FreeBSD, useful inspection commands include:

```sh
sockstat -4 -l
sockstat -4 -P tcp
netstat -an -p tcp
sudo tcpdump -tttt -i lo0 -n port 5000
```

`sockstat` and the resource measurement helper are FreeBSD-specific. macOS
supports the server and Python harness, but uses different socket inspection
tools. Packet capture may need elevated privileges.

For connection-count measurements, see [the scalability guide](scalability.md).
The archived [report](report.pdf) discusses the original observations; its
screenshots were not available for this publication.
