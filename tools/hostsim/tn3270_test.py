#!/usr/bin/env python3
"""tn3270_test.py - a network terminal for the tests (see run_tests.sh)

    tn3270_test.py PORT [WAIT_FOR | =TYPE | @enter | @clear]...

Connects to BMMainframe's 3270 port as a TN3270 program does (RFC 1576), then
does each argument in order: waits until the mainframe has sent a text, or
types one and presses Enter ("=" alone: Enter). "@enter" and "@clear" press the key
a second after connecting. Prints what it does; the exit status is 0 if everything
came within 50 seconds.

This file is part of BMMainframe, a bare metal IBM System/370 emulator for the
Raspberry Pi. See LICENSE for licensing details.
"""

import re
import socket
import sys
import time

IAC, DONT, DO, WONT, WILL, SB, SE, EOR = 255, 254, 253, 252, 251, 250, 240, 239
BINARY, TERMINAL_TYPE, END_OF_RECORD = 0, 24, 25
DEADLINE = time.time() + 50


def connect(port):
    while True:
        try:
            return socket.create_connection(("127.0.0.1", port), 5)
        except OSError:
            if time.time() > DEADLINE:
                sys.exit("no connection")
            time.sleep(0.05)


class Terminal:
    def __init__(self, port):
        self.sock = connect(port)
        self.sock.settimeout(0.2)
        self.raw = b""
        self.record = b""
        self.seen = ""
        self.cursor = b"\x40\x40"

    def poll(self):
        try:
            data = self.sock.recv(4096)
        except socket.timeout:
            return
        if not data:
            sys.exit("the connection was closed after %r" % self.seen[-600:])
        self.raw += data
        while self.raw:
            if self.raw[0] != IAC:
                end = self.raw.find(bytes([IAC]))
                end = len(self.raw) if end < 0 else end
                self.record += self.raw[:end]
                self.raw = self.raw[end:]
            elif len(self.raw) < 2:
                return
            elif self.raw[1] == IAC:
                self.record += b"\xff"
                self.raw = self.raw[2:]
            elif self.raw[1] == EOR:
                self.raw = self.raw[2:]
                self.got_record()
            elif self.raw[1] == SB:
                end = self.raw.find(bytes([IAC, SE]))
                if end < 0:
                    return
                if self.raw[2:4] == bytes([TERMINAL_TYPE, 1]):
                    self.sock.sendall(bytes([IAC, SB, TERMINAL_TYPE, 0]) + b"IBM-3278-2-E" + bytes([IAC, SE]))
                self.raw = self.raw[end + 2:]
            elif len(self.raw) < 3:
                return
            else:
                verb, option = self.raw[1:3]
                self.raw = self.raw[3:]
                known = option in (BINARY, TERMINAL_TYPE, END_OF_RECORD)
                if verb == DO:
                    self.sock.sendall(bytes([IAC, WILL if known else WONT, option]))
                elif verb == WILL:
                    self.sock.sendall(bytes([IAC, DO if known else DONT, option]))

    def got_record(self):
        # Orders and addresses are taken out, near enough to find words in.
        data = self.record
        self.record = b""
        if data[:1] == b"\xf3":  # Write Structured Field: a Query, answered with none
            self.send(b"\x88" + b"\x00\x0e\x81\x80\x80\x81" + bytes(8))
            return
        text = re.sub(rb"\x11..|\x1d.|\x3c...|\x12..|\x28..|\x29.(..)*?", b" ", data, flags=re.S)
        self.seen += text.decode("cp037", "replace")

    def send(self, data):
        self.sock.sendall(data.replace(b"\xff", b"\xff\xff") + bytes([IAC, EOR]))

    def type(self, text):
        self.send(b"\x7d" + self.cursor + b"\x11" + self.cursor + text.encode("cp037"))


def main():
    terminal = Terminal(int(sys.argv[1]))
    for step in sys.argv[2:]:
        if step in ("@clear", "@enter"):
            # Once the connection is made up: the first screen's cleared by then.
            end = time.time() + 1.0
            while time.time() < end:
                terminal.poll()
            if step == "@clear":
                terminal.send(b"\x6d")
            else:
                terminal.send(b"\x7d" + terminal.cursor)
            print("pressed", step[1:])
            continue
        if step.startswith("="):
            time.sleep(0.3)
            terminal.seen = ""
            terminal.type(step[1:])
            print("typed", step[1:])
            continue
        while step.lower() not in terminal.seen.lower():
            if time.time() > DEADLINE:
                sys.exit("no %r in %r" % (step, terminal.seen[-600:]))
            terminal.poll()
        print("found", step)


main()
