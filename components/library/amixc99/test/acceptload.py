#!/usr/bin/env python3
"""acceptload.py -- the PC side of accepttest: many short TCP connections.

    acceptload.py HOST PORT [-n 1000] [-j 8] [-t 10]

Each connection must get "OK <n>" within -t seconds.  Prints one line per
100 connections and a summary: ok, timeout (connected, nothing read: the
wedge sshd showed), refused/other.  Exit 1 if any connection timed out.
"""
import argparse
import socket
import sys
import time
from concurrent.futures import ThreadPoolExecutor


def one(host, port, timeout):
    try:
        with socket.create_connection((host, port), timeout=timeout) as c:
            c.settimeout(timeout)
            data = c.recv(64)
            return "ok" if data.startswith(b"OK ") else "short"
    except socket.timeout:
        return "timeout"
    except ConnectionRefusedError:
        return "refused"
    except OSError as e:
        return "other:%s" % e.__class__.__name__


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("host")
    ap.add_argument("port", type=int)
    ap.add_argument("-n", type=int, default=1000)
    ap.add_argument("-j", type=int, default=8)
    ap.add_argument("-t", type=float, default=10.0)
    a = ap.parse_args()
    count = {}
    t0 = time.time()
    with ThreadPoolExecutor(a.j) as ex:
        for i, r in enumerate(ex.map(lambda _: one(a.host, a.port, a.t), range(a.n)), 1):
            count[r] = count.get(r, 0) + 1
            if i % 100 == 0:
                print("%5d  %6.1fs  %s" % (i, time.time() - t0, " ".join("%s=%d" % kv for kv in sorted(count.items()))),
                      flush=True)
    print("summary: %s" % " ".join("%s=%d" % kv for kv in sorted(count.items())))
    return 1 if count.get("timeout") else 0


if __name__ == "__main__":
    sys.exit(main())
