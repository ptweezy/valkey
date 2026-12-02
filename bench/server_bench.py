#!/usr/bin/env python3
"""Server-side PFCOUNT cost, base vs head, the way the PR 5226 review measured it.

    server_bench.py --base path/to/valkey-server --head path/to/valkey-server
                    [--rounds 7] [--server-cpu 2] [--client-cpu 3]

Both servers load the same RDB, so the keys are byte identical. Each round
starts base then head (order alternates by round), runs every case, and
reads usec_per_call for PFCOUNT from INFO commandstats. Dense cases mark the
cached cardinality invalid with SETRANGE before every PFCOUNT, so each call
recomputes the histogram; SETRANGE is counted separately and not reported.
Prints median (min-max) per case and head-vs-base speed.
"""
import argparse, os, shutil, socket, statistics, subprocess, sys, tempfile, time

CASES = [
    # name, setup keys, commands per measurement
    ("dense ~5K", [("d5k", 5000)], lambda: [[b"SETRANGE", b"d5k", b"15", b"\x80"], [b"PFCOUNT", b"d5k"]]),
    ("dense ~200K", [("d200k", 200000)], lambda: [[b"SETRANGE", b"d200k", b"15", b"\x80"], [b"PFCOUNT", b"d200k"]]),
    ("dense ~1M", [("d1m", 1000000)], lambda: [[b"SETRANGE", b"d1m", b"15", b"\x80"], [b"PFCOUNT", b"d1m"]]),
    ("raw 2x1M", [("r1", 1000000), ("r2", 1000000)], lambda: [[b"PFCOUNT", b"r1", b"r2"]]),
    ("raw 5x1M", [("r%d" % i, 1000000) for i in range(1, 6)], lambda: [[b"PFCOUNT"] + [b"r%d" % i for i in range(1, 6)]]),
    ("cached (control)", [("d1m", 1000000)], lambda: [[b"PFCOUNT", b"d1m"]]),
]


def resp(args):
    out = [b"*%d\r\n" % len(args)]
    for a in args:
        out.append(b"$%d\r\n%s\r\n" % (len(a), a))
    return b"".join(out)


class Conn:
    def __init__(self, port):
        for _ in range(200):
            try:
                self.s = socket.create_connection(("127.0.0.1", port))
                break
            except OSError:
                time.sleep(0.05)
        else:
            raise RuntimeError("server on port %d did not start" % port)
        self.s.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
        self.buf = b""

    def _line(self):
        while b"\r\n" not in self.buf:
            chunk = self.s.recv(1 << 16)
            if not chunk:
                raise RuntimeError("connection closed")
            self.buf += chunk
        line, self.buf = self.buf.split(b"\r\n", 1)
        return line

    def _exact(self, n):
        while len(self.buf) < n + 2:
            self.buf += self.s.recv(1 << 16)
        data, self.buf = self.buf[:n], self.buf[n + 2:]
        return data

    def reply(self):
        line = self._line()
        t, rest = line[:1], line[1:]
        if t in (b"+", b":"):
            return rest
        if t == b"-":
            raise RuntimeError(rest.decode())
        if t == b"$":
            n = int(rest)
            return None if n < 0 else self._exact(n)
        if t == b"*":
            return [self.reply() for _ in range(int(rest))]
        raise RuntimeError("bad reply %r" % line)

    def call(self, *args):
        self.s.sendall(resp([a if isinstance(a, bytes) else str(a).encode() for a in args]))
        return self.reply()

    def pipeline(self, cmds, times, batch=500):
        payload = b"".join(resp(c) for c in cmds)
        left = times
        while left:
            n = min(batch, left)
            self.s.sendall(payload * n)
            for _ in range(n * len(cmds)):
                self.reply()
            left -= n


def start(binary, port, workdir, cpu):
    cmd = [binary, "--port", str(port), "--save", "", "--appendonly", "no", "--dir", workdir,
           "--dbfilename", "bench.rdb", "--daemonize", "no", "--logfile", os.path.join(workdir, "log%d.txt" % port)]
    if cpu is not None and shutil.which("taskset"):
        cmd = ["taskset", "-c", str(cpu)] + cmd
    p = subprocess.Popen(cmd, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    c = Conn(port)
    while True:
        try:
            if c.call("PING") == b"PONG":
                break
        except RuntimeError as e:  # LOADING
            if "LOADING" not in str(e):
                raise
        time.sleep(0.05)
    return p, c


def stop(p, c):
    try:
        c.call("SHUTDOWN", "NOSAVE")
    except Exception:
        pass
    p.wait(timeout=30)


def build_rdb(binary, workdir, port):
    p, c = start(binary, port, workdir, None)
    keys = {}
    for _, ks, _ in CASES:
        keys.update(dict(ks))
    for key, n in sorted(keys.items()):
        kb = key.encode()
        batch = []
        for i in range(n):
            batch.append(b"%s:%d" % (kb, i))
            if len(batch) == 1000:
                c.s.sendall(resp([b"PFADD", kb] + batch))
                batch = []
                c.reply()
        if batch:
            c.call(b"PFADD", kb, *batch)
        enc = c.call("PFDEBUG", "ENCODING", key)
        if enc != b"dense":
            raise RuntimeError("%s is %s, expected dense" % (key, enc))
    c.call("SAVE")
    stop(p, c)


def usec_per_call(c, cmd=b"pfcount"):
    info = c.call("INFO", "commandstats").decode()
    for line in info.splitlines():
        if line.startswith("cmdstat_%s:" % cmd.decode()):
            f = dict(kv.split("=") for kv in line.split(":", 1)[1].split(","))
            # usec / calls instead of usec_per_call, which INFO rounds to 0.01
            return float(f["usec"]) / float(f["calls"])
    raise RuntimeError("no stats for " + cmd.decode())


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--base", required=True)
    ap.add_argument("--head", required=True)
    ap.add_argument("--extra", action="append", default=[], metavar="NAME=PATH",
                    help="more servers to compare against base")
    ap.add_argument("--rounds", type=int, default=7)
    ap.add_argument("--calls", type=int, default=60000)
    ap.add_argument("--server-cpu", type=int, default=None)
    ap.add_argument("--client-cpu", type=int, default=None)
    ap.add_argument("--pause", type=float, default=2.0, help="seconds between runs")
    a = ap.parse_args()
    if a.client_cpu is not None and hasattr(os, "sched_setaffinity"):
        os.sched_setaffinity(0, {a.client_cpu})
    work = tempfile.mkdtemp(prefix="hllbench-")
    print("building dataset ...", flush=True)
    build_rdb(a.base, work, 7390)
    bins = [("base", a.base), ("head", a.head)] + [tuple(e.split("=", 1)) for e in a.extra]
    paths = dict(bins)
    names = [n for n, _ in bins]
    res = {(b, n): [] for b in names for n, _, _ in CASES}
    for r in range(a.rounds):
        order = names if r % 2 == 0 else names[::-1]
        for which in order:
            p, c = start(paths[which], 7391, work, a.server_cpu)
            for name, _, cmds in CASES:
                calls = a.calls if "5x" not in name else a.calls * 2 // 3
                c.pipeline(cmds(), 200)  # warm up
                c.call("CONFIG", "RESETSTAT")
                c.pipeline(cmds(), calls)
                res[(which, name)].append(usec_per_call(c))
                time.sleep(a.pause)
            stop(p, c)
        print("round %d/%d done" % (r + 1, a.rounds), flush=True)
    shutil.rmtree(work, ignore_errors=True)
    hdr = "| case | " + " | ".join("%s (us)" % n for n in names) + " | " + \
        " | ".join("%s vs base" % n for n in names[1:]) + " |"
    print("\n" + hdr + "\n|" + "---|" * (len(names) * 2))
    for name, _, _ in CASES:
        meds = [statistics.median(res[(n, name)]) for n in names]
        cells = ["%.2f (%.2f-%.2f)" % (m, min(res[(n, name)]), max(res[(n, name)])) for n, m in zip(names, meds)]
        ratios = ["%.2fx" % (meds[0] / m if m else 0) for m in meds[1:]]
        print("| %s | %s | %s |" % (name, " | ".join(cells), " | ".join(ratios)))


if __name__ == "__main__":
    main()
