# Changelog

## 0.5.0 – 2026-12-30

- The operator's console over the network: a TN3270 program such as `c3270` connected to
  port 3271 shows the same console as the Raspberry Pi's screen, and commands can be given
  on either. It has no password, so it is off until *Network*, *Console over the Network*
  switches it on: see [the user guide](docs/USER_GUIDE.md#the-console-over-the-network)
- The menu's yes or no questions are shown whole. Longer ones were cut off after 36
  characters

Tested on a Raspberry Pi 5 over Wi-Fi with TK5: commands given on the Pi and from another
computer, four programs connected at once, one connecting again and again, and TK5's
shutdown from the network. Not run on a Raspberry Pi 4 yet.

## 0.4.0 – 2026-12-27

- Card readers that take jobs over the network, as Hercules has them (`sockdev` in the
  configuration): TK5 takes a job sent to port 3505, for example with
  `nc 192.168.1.50 3505 < job.jcl`. Everyone on the network can send one: see
  [INSTALLING_TK5.md](docs/INSTALLING_TK5.md#jobs-over-the-network). *Network*, *Jobs over
  the Network* switches it off
- Jobs can give more of Hercules's commands: `devinit 00C NAME.jcl` puts a deck in a card
  reader, `devinit 00E NAME.txt` sets a printer or punch to another file, and `devlist`
  lists the devices and their files
- Every card reader has its own decks waiting, not just the first
- A deck that came just when MVS was done with the one before could stay in the reader
  until the next one: MVS is told again
- A connection whose far end had sent everything and closed before it was answered was
  lost, as happened to one of six short jobs sent at once, and the sender waited for ever
  (Circle)
- Connections broken off just then, one after the other, could stop the Raspberry Pi: one
  that was gone and a new one could have the same number (Circle)

Tested on a Raspberry Pi 5 over Wi-Fi with TK5's compressed disks: jobs over the network,
60 of them six at a time, more than 200 connections broken off, and a job with `devlist`
and `devinit`. Not run on a Raspberry Pi 4 yet.

## 0.3.0 – 2026-12-27

- TCP/IP for the mainframe's programs, by the instruction Hercules has for it: TK5's web
  server (port 8080) and FTP server (port 2121) work. They start with TK5, for everyone on
  the network: see [INSTALLING_TK5.md](docs/INSTALLING_TK5.md#the-web-and-ftp-servers).
  *Network*, *TCP/IP for Programs* switches it off
- The network keeps working while the processor is busy. It got no time then, unless the
  picture changed: setting up a remote terminal could take 27 seconds, and requests to the
  web UI and downloads crawled or broke off
- Connections are no longer reset now and then as they are opened, when the Raspberry Pi
  was slow to answer
- Wi-Fi tries again when the access point drops the Pi while it joins. It could wait for
  an answer for ever then, and stay without a network until the next start
- A terminal over the network is no longer sent a screen that breaks off within an order,
  when the system halts it: `c3270` refuses such a screen

Tested on a Raspberry Pi 5 and a Raspberry Pi 4, over Wi-Fi, with TK5 on compressed
disks: its web and FTP servers, four network terminals at once, TSO, and the web UI
while jobs run. On the Pi 5, a dataset made in TSO was still there after a shutdown and
restart. On the Pi 4, jobs that mount tapes, and a bzip2 tape. The Pi 4 ran a version
just before the last two changes above (Wi-Fi joining again, and screens that break
off), which are tested only on a PC: neither fault came up on the Pi 5.

## 0.2.0 – 2026-12-27

- Compressed disk images (CCKD) are read and written as they are: TK5 needs 0.3 GB on
  the card, not 12, and no conversion. The disk on the card stays whole if the Pi is
  switched off at any moment, and Hercules can go on with it
- Tapes compressed with bzip2 are read
- Jobs can mount tapes with Hercules's command, `devinit 480 NAME.aws`, from the
  system's folder or the card's `tapes`, and take them off (`devinit 480 *`)
- The processor's work takes about half the time: on the PC, starting TK5 took 22
  billion cycles instead of 44, and a Raspberry Pi 5 reaches 20 MIPS, not 8. As TK5
  waits for itself much of the time, it is ready about 15 seconds sooner there.
  Memory is reached without a call when it is in the translation buffer, fields are
  moved and compared whole, a disk that nothing waits for passes the rest of a record
  in one step, and the simulator is built without its tracing

Tested on a Raspberry Pi 5: TK5 starts and shuts down, from ordinary and from
compressed disks. Tapes mounted by jobs and bzip2 tapes are tested only with the PC
simulator, and this version hasn't run on a Pi 4 yet.

## 0.1.0 – 2026-12-26

The first version: an IBM System/370 on Richard Cornwell's simulator (3aefc1c),
from BMAdam's kernel, network, web UI and updater.

- MVS 3.8j starts, runs jobs and TSO, and shuts down
- TK5 works: 3380 and 3390 disks, 16 groups of disks, and configurations with
  `INCLUDE` and variables
- Tape drives, with Hercules's `.het` and `.aws` tapes, mounted and made in the
  menu or mounted in the web UI
- The operator's typewriter (1052, 3215), 1442 card readers, cards of the
  configuration's readers, and blank disks made in the menu: MVS can be installed
  from its tapes ([docs/INSTALLING_MVS.md](docs/INSTALLING_MVS.md))
- 1403 and 3211 printers. What is printed, and tapes, are written to the card in
  large pieces
- Shuts MVS (and TK5) down from the menu, and then the Pi
- The disks' tracks are kept in memory (up to 1 GB), and only those needed are
  read, not whole cylinders
- Four 3270 terminals on the screen, four more over the network (TN3270)
- Hercules configuration files and uncompressed disk images
- Jobs from the menu and the web UI; the printers print to files
- Changes to the simulator (src/patches/sims): the time of day clock ran 2.3%
  slow, floating point rounding (LRER, LRDR), idle disks kept turning, a
  changed cylinder was written only when the disk moved on, and more of the
  3270's commands, and terminals
  that got stuck when they connected or disconnected during a command. A
  printer stopped for good if it was started again while a chain of commands
  was between two of them. Empty card readers with Hercules's `eof`, and
  programs' commands for Hercules (DIAGNOSE 8). 3211 printers. A 3380's or
  3390's file mask with its authorization bit was refused, and a device with an
  address ending in 80 didn't go on after the first of a chain of commands. An
  interruption the program asked for (PCI) in a chain that began with a skip or a
  space told of the chain's end, so JES2 printed parts of long listings twice

Tested:

- On a Raspberry Pi 5, this version: TK5 starting, its console, TSO, printing, the
  time zone setting, and shutting down from the menu
- On a Raspberry Pi 4, with a development version from the same day: TK5 starting,
  its console, TSO, and shutting down from the menu
- Only with the PC simulator so far: the typewriter, 1442 readers, blank disks, and
  the installation of MVS from its tapes

Known problems:

- TK5's web and FTP servers don't run: they need Hercules's TCP/IP instruction
- Compressed disk images (CCKD) and bzip2 compressed tapes aren't read (0.2.0
  does)
- In one of seven system generations on the PC, MVS once didn't find a program that
  was there (abend S806). The cause isn't known
- Now and then two printed lines come out on one: twice in the 27,000 lines compared
  with Hercules's
