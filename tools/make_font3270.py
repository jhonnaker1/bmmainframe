#!/usr/bin/env python3
#
# make_font3270.py - makes src/port/font_3270.h, the 3270 terminal's 9x16
# characters by EBCDIC code (code page 037), from x3270's 3270gt16.bdf:
#
#   python3 tools/make_font3270.py
#
# This file is part of BMMainframe, a bare metal IBM System/370 emulator for
# the Raspberry Pi. See LICENSE for licensing details.
#
import os

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
# The font's names for ASCII and Latin-1 characters; letters and digits are
# themselves.
NAMES = {
    " ": "space", "!": "exclam", '"': "quotedbl", "#": "numbersign", "$": "dollar",
    "%": "percent", "&": "ampersand", "'": "apostrophe", "(": "parenleft", ")": "parenright",
    "*": "asterisk", "+": "plus", ",": "comma", "-": "minus", ".": "period", "/": "slash",
    ":": "colon", ";": "semicolon", "<": "less", "=": "equal", ">": "greater",
    "?": "question", "@": "at", "[": "bracketleft", "\\": "backslash", "]": "bracketright",
    "^": "asciicircum", "_": "underscore", "`": "grave", "{": "braceleft", "|": "bar",
    "}": "braceright", "~": "asciitilde", "\u00a1": "exclamdown", "\u00a2": "cent",
    "\u00a3": "sterling", "\u00a4": "currency", "\u00a5": "yen", "\u00a6": "brokenbar",
    "\u00a7": "section", "\u00a8": "diaeresis", "\u00a9": "copyright", "\u00aa": "ordfeminine",
    "\u00ab": "guillemotleft", "\u00ac": "notsign", "\u00ad": "hyphen", "\u00ae": "registered",
    "\u00af": "macron", "\u00b0": "degree", "\u00b1": "plusminus", "\u00b2": "twosuperior",
    "\u00b3": "threesuperior", "\u00b4": "acute", "\u00b5": "mu", "\u00b7": "periodcentered", "\u00b6": "apl_paragraph",
    "\u00b8": "cedilla", "\u00b9": "onesuperior", "\u00ba": "masculine", "\u00bb": "guillemotright",
    "\u00bc": "onequarter", "\u00bd": "onehalf", "\u00be": "threequarters",
    "\u00bf": "questiondown", "\u00d7": "multiply", "\u00f7": "division", "\u00df": "ssharp",
    "\u00e6": "ae", "\u00c6": "AE", "\u00f8": "oslash", "\u00d8": "Ooblique", "\u00e5": "aring",
    "\u00c5": "Aring", "\u00d0": "ETH", "\u00f0": "eth", "\u00de": "THORN", "\u00fe": "thorn",
}
import unicodedata
ACCENT = {"GRAVE": "grave", "ACUTE": "acute", "CIRCUMFLEX": "circumflex", "TILDE": "tilde",
          "DIAERESIS": "diaeresis", "CEDILLA": "cedilla"}


def name_of(c):
    if c.isascii() and c.isalnum():
        return c
    if c in NAMES:
        return NAMES[c]
    n = unicodedata.name(c, "")
    if " WITH " in n:
        base, accent = n.split(" WITH ")
        letter = base.split()[-1]
        return (letter.lower() if "SMALL" in base else letter) + ACCENT.get(accent, "?")
    return None


glyphs, name, rows = {}, None, None
for line in open(os.path.join(ROOT, "third_party/x3270/3270gt16.bdf"), encoding="latin-1"):
    w = line.split()
    if not w:
        continue
    if w[0] == "STARTCHAR":
        name, rows = line[len("STARTCHAR"):].strip(), None
    elif w[0] == "BITMAP":
        rows = []
    elif w[0] == "ENDCHAR":
        glyphs.setdefault(name, rows)
        rows = None
    elif rows is not None:
        rows.append(int(w[0], 16) >> 7)

EXTRA = {0x1c: "dup", 0x1e: "fm"}
OIA = {"HUMAN": "human", "CLOCKL": "clockleft", "CLOCKR": "clockright", "BOX4": "box4",
       "UNDERA": "underA", "UPSHIFT": "upshift", "INSERT": "insert", "KEYL": "keyleft",
       "KEYR": "keyright", "BOXSOLID": "boxsolid"}
table = [[0] * 16 for _ in range(256 + len(OIA))]
missing = []
for code in range(256):
    if code in EXTRA:
        table[code] = glyphs[EXTRA[code]]
        continue
    if code < 0x40 or code == 0xff:
        continue                       # shown as blanks
    c = bytes([code]).decode("cp037")
    c = " " if c == "\u00a0" else c
    n = name_of(c)
    if n in glyphs:
        table[code] = glyphs[n]
    else:
        missing.append("%02X %r %s" % (code, c, n))
if missing:
    raise SystemExit("no picture for: " + ", ".join(missing))
for i, n in enumerate(OIA.values()):
    table[256 + i] = glyphs[n]
with open(os.path.join(ROOT, "src/port/font_3270.h"), "w") as f:
    f.write("/* font_3270.h - made by tools/make_font3270.py from x3270's 3270gt16.bdf\n"
            "   (third_party/x3270, with its licence). Do not edit.\n\n"
            "   A row of a character is 9 bits, the left one bit 8; the first 256\n"
            "   are by EBCDIC code, the rest the status line's signs. */\n\n"
            "#define FONT3270_W 9\n#define FONT3270_H 16\n\nenum {\n")
    for i, n in enumerate(OIA):
        f.write("\tFONT3270_%s = %d,\n" % (n, 256 + i))
    f.write("\tFONT3270_CHARS = %d\n};\n\n" % len(table))
    f.write("static const unsigned short font_3270[FONT3270_CHARS][FONT3270_H] = {\n")
    for i, g in enumerate(table):
        f.write("\t{" + ",".join("0x%x" % r for r in g) + "},  /* %02X */\n" % i)
    f.write("};\n")
print("src/port/font_3270.h: %d characters" % len(table))
