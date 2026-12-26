#!/usr/bin/env python3
"""Makes a system for testing the typewriter, a card reader and blank disks:

    make_test_cards.py FOLDER

A 3215, a 1442 with a program on three cards, and a 2314 whose file isn't
there. The program is IPLed from the reader. It asks for a line on the
typewriter, repeats it and stops with wait state 00ABCD.

This file is part of BMMainframe. See LICENSE for licensing details.
"""

import os
import struct
import sys

CODE, TEXT, LINE = 0x200, 0x250, 0x270
WAIT, CCWS = CODE + 0x18, CODE + 0x20


def ccw(command, address, flags, count):
    return struct.pack(">IBBH", command << 24 | address, flags, 0, count)


def main():
    folder = sys.argv[1]
    os.makedirs(folder + "/dasd", exist_ok=True)
    # Chaining 0x40, no error for another length 0x20.
    first = struct.pack(">II", 0, CODE) + ccw(2, CODE, 0x60, 80) + ccw(2, TEXT, 0x20, 80)
    code = struct.pack(">HH", 0x4110, CCWS)       # LA 1,ccws
    code += struct.pack(">HH", 0x5010, 0x48)      # ST 1,72
    code += struct.pack(">HH", 0x9C00, 0x1F)      # SIO 01F
    code += struct.pack(">HH", 0x9D00, 0x1F)      # TIO 01F
    code += struct.pack(">HH", 0x4770, CODE + 12) # BNZ to it
    code += struct.pack(">HH", 0x8200, WAIT)      # LPSW
    code += struct.pack(">II", 0x00020000, 0xABCD)
    code += ccw(0x09, TEXT, 0x60, 14) + ccw(0x0A, LINE, 0x60, 40)
    code += ccw(0x01, TEXT + 14, 0x60, 10) + ccw(0x09, LINE, 0x20, 40)
    text = "TYPE SOMETHINGYOU TYPED ".ljust(80).encode("cp037")
    with open(folder + "/ipl.cards", "wb") as f:
        for card in (first, code, text):
            f.write(card.ljust(80, b"\0"))
    with open(folder + "/test.cnf", "w", encoding="ascii") as f:
        f.write("MAINSIZE 2\n000C 1442 ipl.cards\n001F 3215-C / NOPROMPT\n"
                "0150 2314 dasd/new.2314\n")


main()
