#!/usr/bin/env python3
"""Makes a tape compressed with bzip2, as Hercules's hetupd -b does (BMMainframe
itself only writes zlib): bzip2_tape.py TO.het SERIAL TEXT, a standard label tape
with the data set BMMF.CARDS, or bzip2_tape.py TO.het FROM.aws, a copy.

This file is part of BMMainframe. See LICENSE for licensing details."""

import bz2
import struct
import sys


def write(path, blocks):
    before = 0
    with open(path, "wb") as f:
        for block in blocks:
            flags = 0x40 if not block else 0xA0
            packed = bz2.compress(block, 9) if block else b""
            if block and len(packed) < len(block):
                block, flags = packed, 0xA2
            f.write(struct.pack("<HHBB", len(block), before, flags, 0) + block)
            before = len(block)


def read(path):
    data, at, block = open(path, "rb").read(), 0, b""
    while at < len(data):
        size, _, flags, _ = struct.unpack_from("<HHBB", data, at)
        assert flags & 3 == 0, "the tape is compressed already"
        block += data[at + 6:at + 6 + size]
        at += 6 + size
        if flags & 0x60:
            yield block
            block = b""


def label(text):
    return text.ljust(80).encode("cp037")


if len(sys.argv) == 3:
    write(sys.argv[1], list(read(sys.argv[2])))
else:
    path, serial, text = sys.argv[1:]
    cards = [text.ljust(80).encode("cp037")] * 100
    names = "{}1" + "BMMF.CARDS".ljust(17) + serial.ljust(6) + "00010001" + " " * 6 + " 25001 00000"
    second = "{}2F" + "08000" + "00080" + "0" + "0" + " " * 21 + "B"
    write(path, [
        label("VOL1" + serial.ljust(6) + "0"),
        label(names.format("HDR") + "0" + "000000"), label(second.format("HDR")), b"",
        b"".join(cards), b"",
        label(names.format("EOF") + "0" + "000001"), label(second.format("EOF")), b"", b""])
