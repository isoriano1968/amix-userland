#!/usr/bin/env python3
"""acceptload.py -- the PC side of accepttest: many short TCP connections.

    acceptload.py HOST PORT [-n 1000] [-j 8] [-t 10] [--rst 0.3]

Each connection must get "OK <n>" within -t seconds.  With --rst F, that
fraction of the connections (every 1/F-th) is reset right after connect
(SO_LINGER 0, as an ssh client giving up at ConnectTimeout does) and counts
as "rst".  Prints one line per 100 connections and a summary: ok, rst,
timeout (connected, nothing read: the wedge sshd showed), refused/other.
Exit 1 if any connection timed out.
"""
import argparse
import socket
import struct
import sys
import time
from concurrent.futures import ThreadPoolExecutor


def reset(host, port, timeout):
    try:
        c = socket.create_connection((host, port), timeout=timeout)
        c.setsockopt(socket.SOL_SOCKET, socket.SO_LINGER, struct.pack("ii", 1, 0))
        c.close()
        return "rst"
    except socket.timeout:
        return "timeout"
    except ConnectionRefusedError:
        return "refused"
    except OSError as e:
        return "other:%s" % e.__class__.__name__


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
    ap.add_argument("--rst", type=float, default=0.0)
    a = ap.parse_args()
    every = int(round(1 / a.rst)) if a.rst > 0 else 0
    count = {}
    t0 = time.time()

    def job(i):
        if every and i % every == 0:
            return reset(a.host, a.port, a.t)
        return one(a.host, a.port, a.t)

    with ThreadPoolExecutor(a.j) as ex:
        for i, r in enumerate(ex.map(job, range(a.n)), 1):
            count[r] = count.get(r, 0) + 1
            if i % 100 == 0:
                print("%5d  %6.1fs  %s" % (i, time.time() - t0, " ".join("%s=%d" % kv for kv in sorted(count.items()))),
                      flush=True)
    print("summary: %s" % " ".join("%s=%d" % kv for kv in sorted(count.items())))
    return 1 if count.get("timeout") else 0


if __name__ == "__main__":
    sys.exit(main())
