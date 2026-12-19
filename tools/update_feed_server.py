"""Serves a folder over HTTP on 127.0.0.1 for FORMA's self-update test (tools/test_update.ps1).

Only this computer can connect. --rate limits the transfer speed so that the download progress
bar can be watched. Prints "listening on <port>" once it accepts connections.
"""
import argparse
import functools
import http.server
import sys
import time


class Handler(http.server.SimpleHTTPRequestHandler):
    rate = 0  # bytes per second, 0 = unlimited

    def copyfile(self, source, outputfile):
        if not self.rate:
            return super().copyfile(source, outputfile)
        while True:
            buf = source.read(64 * 1024)
            if not buf:
                break
            outputfile.write(buf)
            time.sleep(len(buf) / self.rate)

    def log_message(self, fmt, *args):
        sys.stderr.write("feed: " + (fmt % args) + "\n")


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--dir", required=True, help="folder to serve")
    ap.add_argument("--port", type=int, default=0, help="port (0: any free port)")
    ap.add_argument("--rate", type=int, default=0, help="bytes per second (0: unlimited)")
    a = ap.parse_args()
    Handler.rate = a.rate
    server = http.server.ThreadingHTTPServer(("127.0.0.1", a.port), functools.partial(Handler, directory=a.dir))
    print(f"listening on {server.server_address[1]}", flush=True)
    server.serve_forever()


if __name__ == "__main__":
    main()
