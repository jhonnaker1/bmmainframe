#!/usr/bin/env python3
"""make_test_disk.py - a mainframe for the tests: make_test_disk.py FOLDER

Operating systems are too big for the tests to carry, so this writes a disk
(a 2311, test.2311, in Hercules's CKD format) with a program of its own to IPL,
and the configuration for it, test.cnf. The program writes a line on terminal
010, copies what is typed there back to it, and rings the alarm; "stop" ends in
a disabled wait state with 0ABC as its address.

This file is part of BMMainframe, a bare metal IBM System/370 emulator for the
Raspberry Pi. See LICENSE for licensing details.
"""

import os
import struct
import sys

CYLINDERS, HEADS, TRACK = 204, 10, 4096
BASE = 0x1000


def ebcdic(text):
    return text.encode("cp037")


def ccw(command, address, flags, count):
    return struct.pack(">II", command << 24 | address, flags << 24 | count)


# The program, with labels: what is given as text is an address in it.
CODE = [
    ("start", "05C0"),                      # BALR 12,0 (12 is start+2)
    (None, "D20700780000", None, "io_psw"), # MVC 120(8),io_psw: where it goes on
    ("show", "41100000", "write"),          # LA 1,write
    (None, "50100048"),                     # ST 1,72: the channel address word
    ("write_it", "9C000010"),               # SIO 010
    ("write_busy", "9D000010"),             # TIO 010
    (None, "47200000", "write_busy"),       # BC 2: still busy
    ("poll", "82000000", "wait_psw"),       # LPSW: wait for an interrupt
    ("check", "91800044"),                  # TM 68,X'80': attention
    (None, "47800000", "poll"),             # BC 8,poll: no
    (None, "92000044"),                     # MVI 68,0
    (None, "41100000", "read"),             # LA 1,read
    (None, "50100048"),
    (None, "9C000010"),                     # SIO 010
    ("read_busy", "9D000010"),
    (None, "47200000", "read_busy"),
    # The input is AID, cursor (2), SBA (3), then the text.
    (None, "D50300000000", "input6", "stop_text"),   # CLC input+6(4),=C'stop'
    (None, "47800000", "stop"),
    (None, "D21300000000", "echo", "input6"),   # MVC echo(20),input+6
    (None, "D71300000000", "input6", "input6"), # XC
    (None, "47F00000", "show"),
    ("stop", "82000000", "stop_psw"),       # LPSW
]


def program():
    where, at = {}, 0
    for item in CODE:
        if item[0]:
            where[item[0]] = at
        at += len(item[1]) // 2
    at = (at + 7) // 8 * 8
    # Erase/write: keyboard on and the alarm; line 1; line 2, what was typed;
    # line 3, a field to type in with the cursor in it.
    out = bytes([0xC7, 0x11, 0x40, 0x40, 0x1D, 0x60]) + ebcdic("BMMAINFRAME TEST DISK")
    out += bytes([0x11, 0xC1, 0x50, 0x1D, 0x68])
    echo = len(out)
    out += b"\0" * 20
    out += bytes([0x11, 0xC2, 0x60, 0x1D, 0x40, 0x13]) + b"\0" * 20
    data = {
        "stop_psw": struct.pack(">II", 0x00020000, 0x00000ABC),
        # Channel 0 may interrupt, and the processor waits.
        "wait_psw": struct.pack(">II", 0x80020000, 0),
        "io_psw": struct.pack(">II", 0, BASE + where["check"]),
        "write": b"", "read": b"",
        "stop_text": ebcdic("stop"), "output": out, "input": b"\0" * 80,
    }
    for name, size in (("stop_psw", 8), ("wait_psw", 8), ("io_psw", 8), ("write", 8), ("read", 8), ("stop_text", 4),
                       ("output", len(out)), ("input", 80)):
        where[name] = at
        at += size
    where["echo"] = where["output"] + echo
    where["input6"] = where["input"] + 6
    data["write"] = ccw(0x05, BASE + where["output"], 0x20, len(out))
    data["read"] = ccw(0x06, BASE + where["input"], 0x20, 80)

    code = bytearray()
    for item in CODE:
        b = bytearray.fromhex(item[1])
        operands = item[2:]
        for i, name in enumerate(operands):
            if name is None:
                continue
            field = 2 + 2 * i
            struct.pack_into(">H", b, field, 0xC000 | (where[name] - 2))
        code += b
    for name in ("stop_psw", "wait_psw", "io_psw", "write", "read", "stop_text", "output", "input"):
        code += b"\0" * (where[name] - len(code)) + data[name]
    return bytes(code)


def record(cylinder, head, number, data):
    return struct.pack(">HHBBH", cylinder, head, number, 0, len(data)) + data


def track(cylinder, head, records=()):
    t = struct.pack(">BHH", 0, cylinder, head) + record(cylinder, head, 0, b"\0" * 8)
    for number, data in enumerate(records, 1):
        t += record(cylinder, head, number, data)
    t += b"\xff" * 8
    return t + b"\0" * (TRACK - len(t))


def main():
    folder = sys.argv[1]
    os.makedirs(folder, exist_ok=True)
    code = program()
    ipl = struct.pack(">II", 0, BASE) + ccw(0x06, BASE, 0x20, len(code)) + b"\0" * 8
    with open(os.path.join(folder, "test.2311"), "wb") as f:
        f.write(struct.pack("<8sIIBBH", b"CKD_P370", HEADS, TRACK, 0x11, 0, 0).ljust(512, b"\0"))
        for cylinder in range(CYLINDERS):
            for head in range(HEADS):
                f.write(track(cylinder, head, (ipl, code) if cylinder == head == 0 else ()))
    with open(os.path.join(folder, "test.cnf"), "w") as f:
        f.write("# A test of BMMainframe\nCPUSERIAL 000611\nMAINSIZE 1\n"
                "0010.2 3270\n000C 3505\n000E 1403 print.txt\n0190 2311 test.2311\n"
                "0191 3350 missing.3350\n0580 3420 tape.aws\n")


main()
