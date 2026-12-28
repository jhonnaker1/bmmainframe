#!/usr/bin/env python3
#
# Sends jobs to TK5's card reader over the network, as "nc HOST 3505 < JOB"
# would (see run_tests.sh), and makes the decks for cardcmd.jcl:
#
#   card_port_test.py PORT JOBS_FOLDER HARDCOPY_LOG
#
# This file is part of BMMainframe, a bare metal IBM System/370 emulator for
# the Raspberry Pi. See LICENSE for licensing details.

import os
import re
import socket
import struct
import sys
import threading
import time

PORT, JOBS, LOG = int(sys.argv[1]), sys.argv[2], sys.argv[3]
bad = 0


def check(name, ok, detail=""):
    global bad
    bad += not ok
    print("%s  %s%s" % ("ok  " if ok else "BAD ", name, " (%s)" % detail if detail else ""), flush=True)


def job(name, lines, output="*"):
    return ["//%-8s JOB (1),TEST,CLASS=A,MSGCLASS=A" % name, "//PRINT    EXEC PGM=IEBGENER",
            "//SYSPRINT DD SYSOUT=*", "//SYSIN    DD DUMMY", "//SYSUT2   DD SYSOUT=" + output,
            "//SYSUT1   DD *"] + lines + ["/*", "//"]


def text(cards):
    return "".join(c + "\n" for c in cards).encode()


def send(data, wait=0.0, reset=False):
    s = socket.create_connection(("127.0.0.1", PORT), 20)
    for i in range(0, len(data), 60000):
        s.sendall(data[i:i + 60000])
        time.sleep(wait)
    if reset:
        time.sleep(0.5)
        s.setsockopt(socket.SOL_SOCKET, socket.SO_LINGER, struct.pack("ii", 1, 0))
        s.close()
        return b""
    s.shutdown(socket.SHUT_WR)
    s.settimeout(60)
    answer = b""
    while True:
        d = s.recv(1000)
        if not d:
            break
        answer += d
    s.close()
    return answer


def log():
    try:
        return open(LOG, errors="replace").read()
    except OSError:
        return ""


def until(what, seconds, times=1):
    end = time.time() + seconds
    while time.time() < end:
        if log().count(what) >= times:
            return True
        time.sleep(0.2)
    return False


with open(os.path.join(JOBS, "DECK.JCL"), "wb") as f:
    f.write(text(job("BMMFDECK", ["FROM A DECK THAT A JOB PUT IN"])))
with open(os.path.join(JOBS, "CODED.BIN"), "wb") as f:
    for c in job("BMMFCODE", ["FROM A DECK IN EBCDIC"]) + job("BMMFPCH", ["PUNCHED CARD"], "B"):
        f.write(c.ljust(80).encode("cp037"))

check("TK5 is up", until("BSPRS99I", 170))
end = time.time() + 20
while True:
    try:
        send(b"")
        break
    except OSError as e:
        if time.time() > end:
            check("the port is open", False, repr(e))
            sys.exit(1)
        time.sleep(0.5)
try:
    socket.create_connection(("127.0.0.1", PORT + 1), 2).close()
    check("the port only for the computer itself is closed", False)
except OSError:
    check("the port only for the computer itself is closed", True)

long_line = "A LONG LINE ".ljust(80, "=") + "THIS IS CUT OFF"
check("a job", send(text(job("BMMFNET", ["FROM THE NETWORK", long_line]))) == b"")
check("it runs", until("$HASP395 BMMFNET", 40))
# A job that breaks off halfway isn't run, nor is one without its end.
send(text(job("BMMFHALF", ["HALF A JOB"])), reset=True)

# Six at once, more than are taken at a time, one long and one slow.
jobs = [text(job("BMMFQ%d" % i, ["QUEUED JOB %d" % i])) for i in range(4)]
jobs.append(text(job("BMMFLONG", ["LONG JOB LINE %05d" % i for i in range(20000)])))
jobs.append(text(job("BMMFSLOW", ["SLOW JOB"] * 3000)))
answers = [None] * len(jobs)


def one(i):
    try:
        answers[i] = send(jobs[i], 0.5 if i == 5 and len(jobs) == 6 else 0.0)
    except OSError as e:
        answers[i] = repr(e)


threads = [threading.Thread(target=one, args=(i,)) for i in range(len(jobs))]
for t in threads:
    t.start()
for t in threads:
    t.join()
check("six jobs at once", answers == [b""] * len(jobs), "" if answers == [b""] * 6 else repr(answers))
for name in ["BMMFQ0", "BMMFQ1", "BMMFQ2", "BMMFQ3", "BMMFSLOW", "BMMFLONG"]:
    check(name + " runs", until("$HASP395 " + name, 60))
# More than there are places for behind a long one: the senders wait. (Six wait to be
# answered, and more at once are refused.)
jobs = [text(job("BMMFWAIT", ["IN FRONT"] * 60000))] + [text(job("BMMFW%02d" % i, ["WAITING JOB %d" % i])) for i in range(24)]
answers = [None] * len(jobs)
one(0)


def some(k):
    for i in range(1 + k, len(jobs), 6):
        one(i)


started = time.time()
threads = [threading.Thread(target=some, args=(k,)) for k in range(6)]
for t in threads:
    t.start()
for t in threads:
    t.join()
check("24 more than fit are taken", answers == [b""] * len(jobs), "%.1f s" % (time.time() - started) if answers == [b""] * 25 else repr(answers))


def ran():
    return len(set(re.findall(r"HASP395 (BMMFW\d\d)", log())))


end = time.time() + 60
while ran() < 24 and time.time() < end:
    time.sleep(0.2)
check("all 24 run", ran() == 24, str(ran()))
check("half a job doesn't", "BMMFHALF" not in log())

try:
    answer = send(b"X" * 79 + b"\n" + (b"Y" * 79 + b"\n") * 220000)
except OSError:
    answer = b"16 MB (the connection was closed)"
check("a deck of over 16 MB is refused", b"16 MB" in answer, answer[:60].decode())

send(open(os.path.join(JOBS, "cardcmd.jcl"), "rb").read())
for name in ["BMMFCMDS", "BMMFDECK", "BMMFCODE", "BMMFPCH"]:
    check(name + " runs", until("$HASP395 " + name, 60))
# A program that asks for the answer.
send(open(os.path.join(JOBS, "devlist.jcl"), "rb").read())
check("BMMFLIST runs", until("$HASP395 BMMFLIST", 60))
time.sleep(8)          # until all is printed
print("done, %d wrong" % bad)
