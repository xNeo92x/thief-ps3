#!/usr/bin/env python3
"""Works with the real console through webMAN (web server and FTP).

  ps3.py status                         temperatures, is a game running
  ps3.py push TARGET                    upload a program (only changed files)
  ps3.py start                          start it, only from the XMB
  ps3.py run TARGET [-t N] [-u TEXT] [-a ARGS] [-c LIST] [-k] [-s] [-T] [COMMAND...]
                                        push, start, print the log for N seconds
                                        or until TEXT, sending the commands, then
                                        end the program (-k: keep it running)
                                        -a: arguments for the engine
                                        -c: console commands for the first frame,
                                        separated by ";"
                                        -s: with sound; without it only -k has any
                                        -T: the time in front of each line of the log
  ps3.py data [FOLDER]                  upload the game data (only changed files)
  ps3.py mirror [FOLDER]                copy the game data into the emulator's folder
  ps3.py get FILE [LOCAL]               fetch a file from the program's folder
  ps3.py stop                           ask the program to end

The console's address comes from PS3_HOST or tools/ps3/local.sh. PS3_BUILD names
another build folder (build-ps3). Everything is
written below /dev_hdd0/game/THGD00001 and nowhere else. The status page also
shows the console's identifiers: this script never prints or stores them.
"""
import argparse
import ftplib
import hashlib
import io
import json
import os
import re
import socket
import subprocess
import sys
import time
import urllib.request

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
TITLE = "THGD00001"
APP = "/dev_hdd0/game/" + TITLE
PORT = 9460
# Files of the user's copy that the port does not use (movies: not yet).
SKIP_DIRS = {"goodies", "making", "saves", "dromed", "extras", "movies"}
SKIP_ENDINGS = (".exe", ".dll", ".ax", ".ico", ".pdf", ".txt", ".wri", ".vdf", ".dat", ".ini", ".url",
                ".zip", ".log", ".lnk", ".hashdb", ".info", ".script", ".msg")


def host():
    address = os.environ.get("PS3_HOST", "")
    local = os.path.join(ROOT, "tools/ps3/local.sh")
    if not address and os.path.exists(local):
        for line in open(local):
            match = re.match(r"\s*(?:export\s+)?PS3_HOST=[\"']?([^\"'\s]+)", line)
            if match:
                address = match.group(1)
    if not address:
        sys.exit("No address: set PS3_HOST (or put PS3_HOST=... into tools/ps3/local.sh)")
    return address


def page(path, timeout=10):
    with urllib.request.urlopen("http://%s%s" % (host(), path), timeout=timeout) as answer:
        return answer.read().decode("latin-1")


def status():
    """(cpu, rsx, on_xmb)"""
    text = re.sub(r"<[^>]*>", " ", page("/cpursx.ps3"))
    cpu = re.search(r"CPU:\s*(\d+)", text)
    rsx = re.search(r"RSX:\s*(\d+)", text)
    xmb = re.search(r"MEM:[^)]*\(XMB\)", text) is not None
    return int(cpu.group(1)) if cpu else -1, int(rsx.group(1)) if rsx else -1, xmb


def connect():
    ftp = ftplib.FTP(host(), timeout=30, encoding="latin-1")
    ftp.login()
    return ftp


class Folder:
    """Uploads files that changed since the last upload.

    What was sent is remembered in build-ps3/uploaded.json (size and SHA-1) and
    compared with the file sizes on the console.
    """

    def __init__(self):
        self.ftp = connect()
        self.state_path = os.path.join(ROOT, "build-ps3", "uploaded.json")
        try:
            self.state = json.load(open(self.state_path))
        except (OSError, ValueError):
            self.state = {}
        self.made = set()
        self.sent = 0

    def size(self, path):
        try:
            self.ftp.voidcmd("TYPE I")
            return self.ftp.size(path)
        except ftplib.all_errors:
            return None

    def make(self, path):
        if path in self.made or len(path) < len(APP):
            return
        self.make(os.path.dirname(path))
        try:
            self.ftp.mkd(path)
        except ftplib.all_errors:
            pass
        self.made.add(path)

    def put(self, local, remote):
        return self.put_bytes(open(local, "rb").read(), remote)

    def put_bytes(self, data, remote):
        assert remote.startswith(APP + "/") and ".." not in remote
        digest = "%d %s" % (len(data), hashlib.sha1(data).hexdigest())
        if self.state.get(remote) == digest and self.size(remote) == len(data):
            return False
        self.make(os.path.dirname(remote))
        self.ftp.storbinary("STOR " + remote, io.BytesIO(data), blocksize=65536)
        if self.size(remote) != len(data):
            sys.exit("Upload of %s is incomplete" % remote)
        self.state[remote] = digest
        self.sent += len(data)
        return True

    def close(self):
        os.makedirs(os.path.dirname(self.state_path), exist_ok=True)
        json.dump(self.state, open(self.state_path, "w"), indent=0)
        self.ftp.quit()


def push(target, arguments="", commands=""):
    folder = Folder()
    app = os.path.join(ROOT, os.environ.get("PS3_BUILD", "build-ps3"), "ps3", target + "-app")
    start = time.time()
    for name in ("PARAM.SFO", "ICON0.PNG", "USRDIR/EBOOT.BIN"):
        folder.put(os.path.join(app, name), APP + "/" + name)
    # The program removes this file when it has read it.
    if arguments or commands:
        lines = arguments.split() + ["commands=" + commands]
        folder.put_bytes("".join(line + "\n" for line in lines).encode(), APP + "/USRDIR/once.txt")
    folder.close()
    print("[ps3] uploaded %.1f MB in %.1f s" % (folder.sent / 1e6, time.time() - start))


def game_files(source):
    """The files the port uses: (path, path relative to the folder)."""
    for directory, names, files in os.walk(source):
        names[:] = sorted(n for n in names if n.lower() not in SKIP_DIRS)
        for name in sorted(files):
            if not name.lower().endswith(SKIP_ENDINGS):
                local = os.path.join(directory, name)
                yield local, os.path.relpath(local, source).replace(os.sep, "/")


def mirror(source):
    emulator = os.environ.get("RPCS3_DIR", os.path.expanduser("~/rpcs3"))
    target = os.path.join(emulator, "config/rpcs3", APP[1:], "USRDIR/THIEF")
    for local, relative in game_files(source):
        copy = os.path.join(target, relative)
        if os.path.exists(copy) and os.path.getsize(copy) == os.path.getsize(local):
            continue
        os.makedirs(os.path.dirname(copy), exist_ok=True)
        subprocess.run(["cp", "--reflink=auto", local, copy], check=True)
    print("[ps3] game data in %s" % target)


def data(source):
    folder = Folder()
    start = time.time()
    count = 0
    for local, relative in game_files(source):
        if folder.put(local, APP + "/USRDIR/THIEF/" + relative):
            count += 1
            print("[ps3] %s (%.1f MB)" % (relative, os.path.getsize(local) / 1e6), flush=True)
    folder.close()
    print("[ps3] %d files, %.1f MB in %.1f s" % (count, folder.sent / 1e6, time.time() - start))


def start():
    cpu, rsx, xmb = status()
    print("[ps3] CPU %d C, RSX %d C" % (cpu, rsx))
    if not xmb:
        sys.exit("A game is running on the console: nothing started")
    if cpu >= 78 or rsx >= 78:
        sys.exit("The console is too warm: nothing started")
    # Right after a program has ended the XMB ignores the first request.
    for attempt in range(4):
        try:
            page("/play.ps3?" + TITLE, timeout=20)
        except OSError as error:
            print("[ps3] webMAN: %s" % error)
        for _ in range(16):
            if answers():
                return
            time.sleep(0.5)
        if not status()[2]:
            return
        print("[ps3] still in the XMB, trying again", flush=True)
    sys.exit("The program did not start")


def answers():
    try:
        socket.create_connection((host(), PORT), timeout=0.5).close()
        return True
    except OSError:
        return False


def ours():
    """Is the running program ours? One that crashed does not answer any more, but
    the status page still names its title."""
    return answers() or TITLE in page("/cpursx.ps3")


def stop():
    try:
        connection = socket.create_connection((host(), PORT), timeout=3)
        connection.sendall(b"quit\n")
        time.sleep(1)
        connection.close()
    except OSError:
        if status()[2] or not ours():
            print("[ps3] no program answers")
            return
    # A program that hangs is ended by webMAN.
    for attempt in ("the program has ended", "the program hung, webMAN has ended it"):
        for _ in range(16):
            if status()[2]:
                print("[ps3] " + attempt)
                return
            time.sleep(0.5)
        if not ours():
            break
        page("/xmb.ps3$exit", timeout=20)
    print("[ps3] the program did not end")


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("action", choices=["status", "push", "start", "run", "data", "mirror", "get", "stop"])
    parser.add_argument("-t", type=float, default=30)
    parser.add_argument("-u", default="")
    parser.add_argument("-a", default="")
    parser.add_argument("-c", default="")
    parser.add_argument("-k", action="store_true")
    parser.add_argument("-s", action="store_true")
    parser.add_argument("-T", action="store_true")
    parser.add_argument("rest", nargs="*")
    options = parser.parse_intermixed_args()
    if options.action == "status":
        cpu, rsx, xmb = status()
        print("[ps3] CPU %d C, RSX %d C, %s" % (cpu, rsx, "in the XMB" if xmb else "a game is running"))
    elif options.action == "push":
        push(options.rest[0])
    elif options.action == "start":
        start()
    elif options.action == "run":
        if answers():
            stop() # an earlier start of ours
        if not status()[2]:
            sys.exit("A game is running on the console: nothing uploaded, nothing started")
        mute = "" if options.s or options.k else "!mute 1"
        push(options.rest[0], options.a, ";".join(filter(None, [mute, options.c])))
        start()
        command = [sys.executable, os.path.join(ROOT, "tools/ps3/console.py"), "--host", host(),
                   "--wait", "40", "--seconds", str(options.t)]
        if options.u:
            command += ["--until", options.u]
        if options.T:
            command += ["--times"]
        subprocess.run(command + options.rest[1:])
        cpu, rsx, _ = status()
        print("[ps3] CPU %d C, RSX %d C" % (cpu, rsx))
        if not options.k:
            stop()
    elif options.action in ("data", "mirror"):
        source = options.rest[0] if options.rest else os.environ.get("THIEF_DATA", os.path.expanduser("~/thief_gold"))
        (data if options.action == "data" else mirror)(source)
    elif options.action == "get":
        name = options.rest[0]
        local = options.rest[1] if len(options.rest) > 1 else os.path.basename(name)
        ftp = connect()
        with open(local, "wb") as file:
            ftp.retrbinary("RETR %s/USRDIR/%s" % (APP, name), file.write, blocksize=65536)
        ftp.quit()
        print("[ps3] %s: %d bytes" % (local, os.path.getsize(local)))
    elif options.action == "stop":
        stop()


if __name__ == "__main__":
    main()
