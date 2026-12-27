# Installation

## What you need

- A Raspberry Pi 5, Pi 500 or Pi 500+, or a Pi 4 Model B or Pi 400
- A microSD card, 8 GB or more: BMMainframe itself needs only a few MB, but an
  MVS system's disks take 2 GB and up. A fast one (A1 or A2) helps
- An HDMI display, ideally one that accepts 720p at 60 Hz
- A USB keyboard
- An operating system (see below)

## Prepare the SD card

1. Download `bmmainframe-v<version>.zip` from the releases page, or build it
   yourself (see [BUILDING.md](BUILDING.md)) and use `build/sdcard/`.
2. Format the SD card as FAT32.
3. Extract the zip to the root of the card, so that the kernels
   (`kernel_2712.img`, `kernel8-rpi4.img`) and `config.txt` are at the top level, not in a folder (a
   Pi 4 or 5 with them in a folder shows its firmware's "not found" screen).
4. Copy your system into a folder in `mainframe` (below), and jobs (`.jcl`) into
   `jobs`.
5. Put the card in the Pi, connect the display and keyboard, and switch on.

There is no image to write and nothing to install on the card beyond
copying the files.

## The operating system

BMMainframe comes without one. A system is a folder in the card's `mainframe`
folder with a Hercules configuration (`.cnf`) and its disk images, compressed or not
(0.1.0 only reads uncompressed ones): [MAINFRAMES.txt](MAINFRAMES.txt) says what works.
FAT32 allows files of up to 4 GB, more than any of the disks.

The easiest is TK5, a ready made MVS. Its compressed disks are copied to the card as they
are: [INSTALLING_TK5.md](INSTALLING_TK5.md) has all the steps, from the download on.

## First boot

The first system on the card is IPLed at once (with a network, as soon as it has
given the time). The first terminal is the operator's console; answer its
messages there. **Ctrl+F2** shows the second one, to log on to TSO.

USB keyboards can be plugged in and out while it runs.

The display is set to 720p at 60 Hz. If you get no picture, see
[Troubleshooting](USER_GUIDE.md#troubleshooting) in the User Guide.

## Networking (optional)

To manage the card's files from a browser, send jobs from it, connect more
terminals and give the mainframe the date, turn on Ethernet or Wi-Fi under *Network* in the menu (**Pause**), then reboot; the
web UI's address is shown at the bottom of the screen. For Wi-Fi, *Scan
for Wi-Fi Networks* lists the networks in range and asks for the password.
See [Networking and the web UI](USER_GUIDE.md#networking-and-the-web-ui).

## Upgrading

BMMainframe installs a release zip itself,
from the web UI's Update page or copied to the card as
`bmmainframe-update.zip`. It asks before it replaces anything, keeps the files
you changed and backs up the rest: see [UPDATER.md](UPDATER.md).

By hand: copy the new release's files over the
old ones, except for files you have changed: `config.txt` and
`cmdline.txt` if you edited them. Your settings (`bmmainframe.cfg`,
`wpa_supplicant.conf`), your profiles, systems and jobs are not in the release zip and stay as they are.

With networking on, a new kernel (`kernel_2712.img` for a Pi 5, 500 or
500+, `kernel8-rpi4.img` for a Pi 4 or 400)
can also be uploaded in the web UI's file manager and started with
**Reboot**. Updates that change other files (the Pi firmware in the root or
in `firmware/`) need the card in a computer.
