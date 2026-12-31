#!/usr/bin/env python3
"""A small debugger for a program running in RPCS3 (rpcs3.sh).

rpcs3_gdb.py program-with-symbols command...

Commands, done one after the other:
  thread=HEX       the thread to look at (default: the one that stopped);
                   the engine is 1000002
  go[=SECONDS]     let the program run (default 10 s)
  regs  chain      registers; call chain
  sample=N:SECONDS stop N times and show where the thread was (default 0.03 s
                   between two stops)
  mem=ADDRESS:N    N bytes of memory; ADDRESS may be rN, rN+OFFSET, *(rN+OFFSET)
  str=ADDRESS      a text
  repeat=N         do the commands behind this one N times
  break=NAME  clear=NAME
                   stop at a function, an address or file.cpp:line. This works
                   only with the emulator's interpreter, not with its compiler
  crash            shorthand for: regs chain

gdb itself does not work with the emulator's GDB server. Connecting stops the
program; it goes on when this script ends.
"""
import collections
import os
import re
import socket
import struct
import subprocess
import sys
import time

TOOLS = os.environ.get("PS3DEV", os.path.expanduser("~/ps3dev")) + "/ppu/bin/ppu-"
STACKS = (0x10000, 0xE0000000)


class Target:
    def __init__(self, port=2345):
        self.socket = socket.create_connection(("127.0.0.1", port), timeout=5)
        self.socket.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
        self.buffer = b""

    def send(self, text):
        data = text.encode()
        self.socket.sendall(b"$%s#%02x" % (data, sum(data) & 255))

    def answer(self, seconds=5.0):
        end = time.time() + seconds
        while True:
            match = re.search(rb"\$([^#]*)#[0-9a-fA-F]{2}", self.buffer)
            if match:
                self.buffer = self.buffer[match.end():]
                self.socket.sendall(b"+")
                return match.group(1).decode("latin-1")
            self.socket.settimeout(max(0.01, end - time.time()))
            try:
                part = self.socket.recv(65536)
            except socket.timeout:
                return None
            if not part:
                raise EOFError
            self.buffer += part

    def command(self, text):
        self.send(text)
        return self.answer() or ""

    def memory(self, address, size):
        result = b""
        while size > 0:
            part = min(size, 1024)
            answer = self.command("m%x,%x" % (address, part))
            if not answer or answer.startswith("E"):
                break
            result += bytes.fromhex(answer)
            address += part
            size -= part
        return result

    def quad(self, address):
        data = self.memory(address, 8)
        return struct.unpack(">Q", data)[0] if len(data) == 8 else 0


class Debugger:
    def __init__(self, elf):
        self.elf = elf
        self.target = Target()
        self.target.command("Hg0")
        self.target.command("?")
        self.thread = None
        self.read_registers()

    def read_registers(self):
        if self.thread is None:
            match = re.search("QC([0-9a-f]+)$", self.target.command("qC"))
            self.thread = int(match.group(1), 16) if match else 0x1000000
        self.target.command("Hg%x" % self.thread)
        data = bytes.fromhex(self.target.command("g").replace("x", "0"))
        self.gpr = struct.unpack(">32Q", data[:256])
        self.fpr = struct.unpack(">32d", data[256:512])
        self.pc = struct.unpack(">Q", data[512:520])[0]
        lr = self.target.command("p43")
        self.lr = int(lr, 16) if re.fullmatch("[0-9a-fA-F]+", lr) else 0

    def names(self, addresses):
        text = subprocess.run([TOOLS + "addr2line", "-Cfpie", self.elf] + ["%x" % a for a in addresses],
                              capture_output=True, text=True).stdout
        root = os.path.realpath(os.path.join(os.path.dirname(__file__), "..", "..")) + "/"
        return text.replace(root, "").rstrip()

    def address(self, name):
        """The code address of a function, a line or a number."""
        if re.fullmatch("0x[0-9a-f]+", name):
            return int(name, 16)
        output = subprocess.run(["gdb", "-nx", "-batch", "-ex", "info line " + name, self.elf],
                                capture_output=True, text=True).stdout
        found = re.findall(r"(?:starts at|is at) address (0x[0-9a-f]+)", output)
        if not found:
            sys.exit("%s: not found. %s" % (name, output.strip()))
        return int(found[0], 16)

    def value(self, text):
        match = re.fullmatch(r"\*\((.*)\)(?:\+(\w+))?", text)
        if match:
            return self.target.quad(self.value(match.group(1))) + int(match.group(2) or "0", 0)
        match = re.fullmatch(r"r(\d+)(?:\+(\w+))?", text)
        if match:
            return self.gpr[int(match.group(1))] + int(match.group(2) or "0", 0)
        return int(text, 16)

    def registers(self):
        print("thread %x  pc %x  lr %x" % (self.thread, self.pc, self.lr))
        for i in range(0, 32, 8):
            print("r%-2d " % i + " ".join("%x" % value for value in self.gpr[i:i + 8]))
        print("f0  " + " ".join("%g" % value for value in self.fpr[:14]))

    def addresses(self):
        chain, stack = [self.pc, self.lr], self.gpr[1]
        while len(chain) < 30 and STACKS[0] <= stack < STACKS[1] and not stack & 15:
            following = self.target.quad(stack)
            if following <= stack or following >= STACKS[1]:
                break
            chain.append(self.target.quad(following + 16))
            stack = following
        # A return address follows the call: look at the call itself.
        return [chain[0]] + [max(a - 4, 0) for a in chain[1:]]

    def chain(self):
        print(self.names(self.addresses()))

    def sample(self, count, seconds):
        thread, chains, start = self.thread, [], time.time()
        for _ in range(count):
            if time.time() - start > 20:
                break
            self.go(seconds)
            self.thread = thread
            self.read_registers()
            chains.append(self.addresses())
        addresses = sorted({a for chain in chains for a in chain})
        text = subprocess.run([TOOLS + "addr2line", "-Cfe", self.elf] + ["%x" % a for a in addresses],
                              capture_output=True, text=True).stdout.splitlines()
        names = {a: re.sub(r"\(.*", "", text[2 * i]) for i, a in enumerate(addresses)}
        total, own = collections.Counter(), collections.Counter()
        for chain in chains:
            functions = [names[a] for a in chain]
            own[functions[0]] += 1
            # The saved return address may belong to the function itself.
            total.update(set(functions[:1] + functions[2:]) or functions)
        count = len(chains)
        print("%d samples: in the function and everything it calls" % count)
        for name, number in total.most_common(45):
            print("%5.1f %%  %s" % (100.0 * number / count, name))
        print("in the function itself")
        for name, number in own.most_common(25):
            print("%5.1f %%  %s" % (100.0 * number / count, name))

    def go(self, seconds):
        self.target.command("Hc-1")
        self.target.send("vCont;c")
        answer = self.target.answer(seconds)
        if os.environ.get("RPCS3_GDB_TRACE"):
            print("-- answer %r" % answer)
        if answer is None:
            self.target.socket.sendall(b"\x03")
            answer = self.target.answer(3)
        match = re.search("thread:([0-9a-f]+)", answer or "")
        self.thread = int(match.group(1), 16) if match else None
        self.read_registers()

    def run(self, commands):
        for index, command in enumerate(commands):
            name, _, argument = command.partition("=")
            if name == "thread":
                self.thread = int(argument, 16)
                self.read_registers()
            elif name == "break":
                self.target.command("Z0,%x,4" % self.address(argument))
            elif name == "clear":
                self.target.command("z0,%x,4" % self.address(argument))
            elif name == "go":
                self.go(float(argument or 10))
            elif name == "regs":
                self.registers()
            elif name == "chain":
                self.chain()
            elif name == "sample":
                count, _, seconds = argument.partition(":")
                self.sample(int(count or 50), float(seconds or 0.03))
            elif name == "crash":
                self.registers()
                self.chain()
            elif name == "mem":
                address, _, size = argument.partition(":")
                address = self.value(address)
                data = self.target.memory(address, int(size or 64))
                for i in range(0, len(data), 16):
                    text = "".join(chr(c) if 32 <= c < 127 else "." for c in data[i:i + 16])
                    print("%08x  %-36s %s" % (address + i, data[i:i + 16].hex(" ", 4), text))
            elif name == "str":
                data = self.target.memory(self.value(argument), 200)
                print("%s: %r" % (argument, data.split(b"\0")[0].decode("latin-1")))
            elif name == "repeat":
                for _ in range(int(argument)):
                    self.run(commands[index + 1:])
                return
            else:
                sys.exit("Unknown command " + command)

    def end(self):
        self.target.send("c")
        time.sleep(0.1)


if __name__ == "__main__":
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    debugger = Debugger(sys.argv[1])
    debugger.run(sys.argv[2:])
    if "crash" not in sys.argv:
        debugger.end()
