#!/usr/bin/env python3
"""Remote console of a running program: prints its log, sends commands.

console.py [--host H] [--seconds N] [--until TEXT] [command...]
Commands are sent first, one per argument. Without --seconds or --until the
console stays open and also sends what is typed.
"""
import argparse
import os
import select
import socket
import sys
import time

PORT = 9460


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--host", default=os.environ.get("PS3_HOST", ""))
    parser.add_argument("--seconds", type=float, default=0)
    parser.add_argument("--until", default="")
    parser.add_argument("--wait", type=float, default=30, help="seconds to wait for the program")
    parser.add_argument("commands", nargs="*")
    options = parser.parse_args()
    if not options.host:
        sys.exit("No address: set PS3_HOST or use --host")

    start = time.time()
    while True:
        try:
            connection = socket.create_connection((options.host, PORT), timeout=2)
            break
        except OSError:
            if time.time() - start > options.wait:
                sys.exit("Nothing answers on port %d" % PORT)
            time.sleep(0.3)
    connection.setblocking(False)
    for command in options.commands:
        connection.sendall(command.encode() + b"\n")

    start = time.time()
    tail = ""
    watched = [connection] + ([] if options.seconds or options.until else [sys.stdin])
    while not options.seconds or time.time() - start < options.seconds:
        ready, _, _ = select.select(watched, [], [], 0.2)
        if sys.stdin in ready:
            line = sys.stdin.readline()
            if not line:
                watched.remove(sys.stdin)
            else:
                connection.sendall(line.encode())
        if connection in ready:
            try:
                data = connection.recv(65536)
            except OSError:
                data = b""
            if not data:
                print("[console] closed")
                break
            text = data.decode("latin-1")
            sys.stdout.write(text)
            sys.stdout.flush()
            tail = (tail + text)[-4096:]
            if options.until and options.until in tail:
                break


if __name__ == "__main__":
    try:
        main()
    except KeyboardInterrupt:
        pass
