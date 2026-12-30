# BMMainframe

BMMainframe is a bare metal IBM System/370 mainframe emulator for the Raspberry
Pi. It runs MVS 3.8j and other systems of the 1970s on Richard Cornwell's
[IBM 360/370 simulator](https://github.com/rcornwell/sims), directly on the
hardware, with no Linux underneath, and shows its 3270 terminals on the Pi's
own screen and keyboard. It is one of a family of such emulators:
[BMC64](https://github.com/randyrossi/bmc64) for the Commodore 64,
[BMA800XL](https://github.com/aminch/bma800xl) for the Atari 800XL,
[BMCoco](https://github.com/jhonnaker1/bmcoco) for the Tandy Color Computer,
[BMApple2](https://github.com/jhonnaker1/bmapple2) for the Apple II,
[BMAtariST](https://github.com/jhonnaker1/bmatarist) for the Atari ST,
[BMTI994A](https://github.com/jhonnaker1/bmti994a) for the TI-99/4A and
[BMTRS80](https://github.com/jhonnaker1/bmtrs80) for the TRS-80.

The kernel, display, sound, network and web UI come from those projects, by way
of BMTRS80 and BMTI994A, which go back to
[BMA800XL](https://github.com/aminch/bma800xl) by Adam Minchinton and
[BMC64](https://github.com/randyrossi/bmc64) by Randy Rossi.

**Thanks to [Richard Cornwell](https://github.com/rcornwell)**, whose
simulator is the mainframe in BMMainframe. The changes made to it here are
BMMainframe's ([src/patches/sims](src/patches/sims)): please report problems here,
not there.

- An **IBM System/370** with up to 16 MB, 2311 to 3390 disks, tape drives, card
  readers and punches, printers and 3270 terminals, set up by a Hercules
  configuration file
- **Tapes** (Hercules's `.het` and `.aws`), mounted from the menu or a browser
- **Shuts MVS down** by itself from the menu, and then the Pi
- Hercules's disk images, compressed (CCKD) or not (CKD), read and written on the SD card
- **Four 3270 terminals on the screen** (Ctrl+F1 to Ctrl+F4), one of them the
  operator's console, with x3270's font, in a 3278's green, a 3279's colours,
  amber or white
- **More terminals over the network**: x3270 and other TN3270 programs
- **The operator's console over the network** as well as on the Pi's screen, if you switch
  it on
- **TCP/IP** for the mainframe's programs: TK5's web and FTP servers work
- Jobs from the card or a USB stick go in the card reader (F12 is a PF key, so
  the menu is on **Pause**), from a browser or over the network; the printers' output
  is in files
- It IPLs by itself at power on, with the date and time from the network
- Several systems on one card, and profiles to switch between them
- Screen captures, a web UI for the card's files, and an updater

## An operating system

BMMainframe comes without one: see [docs/MAINFRAMES.txt](docs/MAINFRAMES.txt) for
what to get and how to put it on the card.

The easiest is TK5, a ready made MVS 3.8j. **Its compressed disks work as they are**,
from BMMainframe 0.2.0 on: copy three folders of the download to the card, 0.3 GB, with
nothing to convert. [docs/INSTALLING_TK5.md](docs/INSTALLING_TK5.md) goes from the
download to the logon. (0.1.0 only reads uncompressed disk images.)

Or build MVS 3.8j from IBM's tapes, as was done then: see
[docs/INSTALLING_MVS.md](docs/INSTALLING_MVS.md).

**Shut the operating system down before switching off.** Unlike the home
computers of the family, a mainframe keeps things in memory that belong on its
disks. BMMainframe writes what the mainframe wrote to the card every second.

## Supported hardware

BMMainframe is made for the **Raspberry Pi 5, Pi 500 and Pi 500+**
(`kernel_2712.img`) and the **Pi 4 Model B and Pi 400** (`kernel8-rpi4.img`), and
has been run on a Pi 5 and a Pi 4. The files for the SD card are in the
[releases](https://github.com/jhonnaker1/bmmainframe/releases). See
[docs/PI5.md](docs/PI5.md) and [docs/PI4.md](docs/PI4.md).

## Keys

| Key                     | 3270                                        |
|-------------------------|---------------------------------------------|
| F1 to F12               | PF1 to PF12; with Shift PF13 to PF24        |
| Alt+1, 2, 3             | PA1, PA2, PA3 (also Page Up, Page Down)     |
| Alt+C, Scroll Lock      | Clear                                       |
| Esc                     | Reset                                       |
| Enter, Shift+Enter      | Enter, new line                             |
| End, Shift+End          | Erase to the end of the field, erase input  |
| Ctrl+F1 to Ctrl+F6      | Terminal 1 to 4, then the typewriters       |
| Pause, Ctrl+F12         | BMMainframe's menu                          |
| Print Screen            | Save a screen capture                       |

See the [User Guide](docs/USER_GUIDE.md) for the rest. All the documents are
listed in [docs/README.md](docs/README.md).

## Building

```
./build_sdcard.sh pi5
```

builds the kernel for a board and stages the SD card files in `build/sdcard/`,
on Linux or macOS. See [docs/BUILDING.md](docs/BUILDING.md). BMMainframe also
runs on a PC, for testing or live in a web page: see
[docs/SIMULATOR.md](docs/SIMULATOR.md).

## How it fits together

```
src/main.cpp, kernel.cpp   Circle kernel: USB, SD card; runs the mainframe on core 1
src/network.cpp, webui/    Ethernet / Wi-Fi and the web UI, from BMC64
src/host.h                 What the kernel offers the emulator
src/port/mainframe.c       The configuration, devices and operator's panel
src/port/simh.c            What the simulator needs of SIMH: events, clock, files
src/port/term3270.c        A 3270 terminal
src/port/terminals.c       The terminals on the screen and on the network
src/port/cardport.c        Card readers on the network
src/port/netconsole.c      The operator's console on the network
src/port/screen.c          The terminal's picture, and its status line
src/port/input.c           The keyboard as a 3270's
src/port/platform.c        The front end: the main loop, settings, web UI requests
src/port/menu.c, osd.c     The menu
src/port/sims.mk           The simulator's source list
src/patches/               Changes to the simulator, Circle and newlib
third_party/sims           The simulator, with the changes made
third_party/x3270          x3270's font
third_party/circle-stdlib  Circle and newlib (submodule)
src/av/, src/v3d/, src/kms Shared Pi 4/5 video, GPU and display drivers
tools/hostsim              Runs the emulator port on a PC for testing
```

## Licence

BMMainframe is free software under the GNU General Public License version 3;
see [LICENSE](LICENSE). It includes software from other projects under their own
licences; see [docs/THIRD_PARTY.md](docs/THIRD_PARTY.md). IBM, System/370 and MVS
are IBM's names; BMMainframe has nothing to do with IBM.
