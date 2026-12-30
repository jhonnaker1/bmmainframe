#!/usr/bin/env python3
"""console_test.py - the console on the network, with a real 3270 program

    console_test.py PORT FOLDER

Two s3270 (from x3270) are connected to PORT, where BMMainframe has the first
terminal on its screen, before the mainframe is IPLed. They answer MVS's
questions and give commands, one in turn with the other, and both must show the
same. FOLDER is the one the simulator runs in: the file console-done is made
there at the end, and the simulator's script goes on.

This file is part of BMMainframe, a bare metal IBM System/370 emulator for the
Raspberry Pi. See LICENSE for licensing details.
"""

import os
import subprocess
import sys
import time

DEADLINE = time.time() + 100
wrong = 0


class Program:
    def __init__(self, port):
        self.p = subprocess.Popen(["s3270", "-model", "3279-4"], stdin=subprocess.PIPE,
                                  stdout=subprocess.PIPE, text=True)
        while True:
            self.do("Connect(127.0.0.1:%s)" % port)
            if self.status[3].startswith("C("):
                return
            if time.time() > DEADLINE:
                sys.exit("no connection")
            time.sleep(0.05)

    def do(self, action):
        self.p.stdin.write(action + "\n")
        self.p.stdin.flush()
        lines = []
        while True:
            line = self.p.stdout.readline().rstrip("\n")
            if line in ("ok", "error", ""):
                self.status = lines.pop().split(" ") if lines else ["", "", "", ""]
                return [text[6:] for text in lines if text.startswith("data: ")]
            lines.append(line)

    def screen(self):
        return [line[:80].rstrip() for line in self.do("Ascii(0,0,24,80)")]

    def wait(self, *texts):
        """Until one of TEXTS is shown: which."""
        while True:
            lines = self.screen()
            for text in texts:
                if any(text in line for line in lines):
                    return text
            if time.time() > DEADLINE:
                sys.exit("no %r in\n%s" % (texts, "\n".join(lines)))
            time.sleep(0.02)

    def enter(self, text):
        while self.status[0] != "U":
            self.do("Wait(5,Unlock)")
        self.do('String("%s")' % text)
        self.do("Enter()")


def check(ok, what):
    global wrong
    print("ok" if ok else "WRONG", what, flush=True)
    wrong += not ok


def same(one, two):
    """Both screens, once they are the same, or after 10 seconds."""
    end = time.time() + 10
    while True:
        a, b = one.screen(), two.screen()
        if a == b or time.time() > end:
            return a, b
        time.sleep(0.05)


def main():
    port, folder = sys.argv[1:3]
    one, two = Program(port), Program(port)
    one.wait("IEA101A")
    check(True, "MVS's first question")
    one.enter("")
    two.wait("HASP426", "IFB010D")
    if two.wait("HASP426", "IFB010D") == "IFB010D":
        two.enter("r 0,u")
        one.wait("HASP426")
        one.enter("r 1,noreq")
    else:
        one.enter("r 0,noreq")
    check(True, "answers from both")
    two.wait("HASP099")
    check(True, "MVS is up")
    # Half a command, and a message meanwhile from the other's.
    one.do('String("d a")')
    two.enter("d t")
    two.wait("IEE136I")
    one.wait("IEE136I")
    check(True, "a command from one, its answer in both")
    for i in range(12):
        who, other = (one, two) if i % 2 else (two, one)
        who.do("EraseInput()")
        # What is looked for is in no command.
        who.enter("$dj%d-%d" % (900 + i, 900 + i))
        for program in (who, other):
            program.wait("$dj%d-%d" % (900 + i, 900 + i))
        a, b = same(who, other)
        if a != b:
            print("\n".join("%-40.40s | %-40.40s" % pair for pair in zip(a, b)))
        check(a == b, "the same screen in both, command %d" % (i + 1))
    # One goes, and comes back.
    one.do("Disconnect()")
    two.enter("d t")
    one = Program(port)
    one.wait("IEE136I")
    a, b = same(one, two)
    check(a == b, "the same screen after connecting again")
    print("done, %d wrong" % wrong)


try:
    main()
finally:
    open(os.path.join(sys.argv[2], "console-done"), "w").close()
