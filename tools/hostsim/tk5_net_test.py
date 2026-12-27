#!/usr/bin/env python3
#
# Uses TK5's web and FTP servers over the network, as a browser and an FTP
# program would (see run_tests.sh):
#
#   tk5_net_test.py PORT_OFFSET
#
# or those of a Raspberry Pi, with HERC01's password asked for, and a big file
# (5 MB) sent too:
#
#   tk5_net_test.py 0 ADDRESS
#
# This file is part of BMMainframe, a bare metal IBM System/370 emulator for
# the Raspberry Pi. See LICENSE for licensing details.

import base64
import ftplib
import getpass
import http.client
import io
import random
import sys
import threading
import time

OFFSET = int(sys.argv[1])
HOST = sys.argv[2] if len(sys.argv) > 2 else "127.0.0.1"
BIG = len(sys.argv) > 2
PASSWORD = getpass.getpass("HERC01's password: ") if BIG else "CUL8TR"
failed = 0


def check(name, ok, detail=""):
    global failed
    if not ok:
        failed += 1
    print("%s  %s%s" % ("ok  " if ok else "BAD ", name, " (%s)" % detail if detail else ""), flush=True)


LOGON = {"Authorization": "Basic " + base64.b64encode(("HERC01:" + PASSWORD).encode()).decode()}


def get(path, timeout=20, headers={}):
    c = http.client.HTTPConnection(HOST, 8080 + OFFSET, timeout=timeout)
    try:
        c.request("GET", path, headers=headers)
        r = c.getresponse()
        return r.status, r.getheader("Server") or "", r.read()
    finally:
        c.close()


class Ftp(ftplib.FTP):
    # The mainframe names the port it knows.
    def makepasv(self):
        host, port = super().makepasv()
        return host, port + OFFSET


def until_up(name, attempt, seconds=170):
    end = time.time() + seconds
    while True:
        try:
            return attempt()
        except (OSError, EOFError, http.client.HTTPException, ftplib.Error) as e:
            if time.time() > end:
                check(name, False, repr(e))
                sys.exit(1)
            time.sleep(0.5)


def connect():
    f = Ftp()
    f.connect(HOST, 2121 + OFFSET, timeout=20)
    return f


status, server, page = until_up("web server", lambda: get("/", 20))
check("web server answers", status in (200, 302, 403, 404), "%d, %d bytes, %s" % (status, len(page), server))
status, server, page = get("/zosmf/info", headers=LOGON)
check("a program behind it answers", status == 200 and b"zosmf" in page.lower(), "%d %r" % (status, page[:60]))

answers = []
threads = [threading.Thread(target=lambda: answers.append(get("/zosmf/info", headers=LOGON)[0])) for _ in range(6)]
[t.start() for t in threads]
[t.join() for t in threads]
check("six at once", answers == [200] * 6, repr(answers))

f = until_up("FTP server", connect)
check("FTP server greets", f.welcome.startswith("220"), f.welcome)
f.login("HERC01", PASSWORD)
lines = []
f.retrlines("LIST 'SYS1.PARMLIB'", lines.append)
f.cwd("'SYS1.PARMLIB'")
members = f.nlst()
check("lists a library", len(members) > 10, "%d members" % len(members))
f.cwd("'HERC01'")

# Both ways, and nothing lost or changed.
random.seed(370)
text = ["%05d %s" % (i, "".join(random.choice("ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789") for _ in range(60)))
        for i in range(3000)]
f.sendcmd("SITE RECFM=FB LRECL=80 BLKSIZE=3120")
start = time.time()
f.storlines("STOR 'HERC01.BMMF.TEXT'", io.BytesIO("\r\n".join(text).encode() + b"\r\n"))
back = []
f.retrlines("RETR 'HERC01.BMMF.TEXT'", back.append)
check("a text there and back", [l.rstrip() for l in back] == text, "%d lines, %.1f s" % (len(back), time.time() - start))
data = bytes(random.randrange(256) for _ in range(80 * 6000))
got = io.BytesIO()
start = time.time()
f.storbinary("STOR 'HERC01.BMMF.DATA'", io.BytesIO(data))
f.retrbinary("RETR 'HERC01.BMMF.DATA'", got.write)
check("480,000 bytes there and back", got.getvalue() == data, "%d bytes, %.1f s" % (len(got.getvalue()), time.time() - start))
if BIG:
    # Faster than the mainframe takes it, for as long as it takes.
    size = 5000000
    f.sendcmd("SITE CYLINDERS PRIMARY=10 SECONDARY=5")
    f.sock.settimeout(300)
    start = time.time()
    f.storbinary("STOR 'HERC01.BMMF.BIG'", io.BytesIO(bytes(range(1, 251)) * (size // 250)))
    spent = time.time() - start
    got = io.BytesIO()
    f.retrbinary("RETR 'HERC01.BMMF.BIG'", got.write)
    check("5 MB there and back", got.getvalue() == bytes(range(1, 251)) * (size // 250),
          "%d bytes; %.0f s there, %.0f s back" % (len(got.getvalue()), spent, time.time() - start - spent))
    f.delete("'HERC01.BMMF.BIG'")
f.delete("'HERC01.BMMF.TEXT'")
f.delete("'HERC01.BMMF.DATA'")

# The mainframe connects to us.
f.set_pasv(False)
lines = []
try:
    f.retrlines("LIST", lines.append)
    check("active mode", True, "%d lines" % len(lines))
except (OSError, EOFError, ftplib.Error) as e:
    check("active mode", False, repr(e))
try:
    f.quit()
except (OSError, EOFError, ftplib.Error) as e:
    check("goodbye", False, repr(e))
print("done, %d wrong" % failed, flush=True)
sys.exit(1 if failed else 0)
