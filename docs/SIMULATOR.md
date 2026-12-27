# Testing and debugging BMMainframe on a PC

BMMainframe isn't tested in QEMU. On the Pi it runs bare metal, on the Circle
kernel with no Linux underneath, and QEMU's Raspberry Pi machines don't
emulate enough of the Pi (its VideoCore display, HDMI sound, USB and Wi-Fi
as BMMainframe uses them) to run it. There would be nothing to strace either:
strace follows a Linux program's system calls, and BMMainframe makes none.

What BMMainframe has instead is a **PC simulator** (`tools/hostsim`, from
BMCoco): the same emulator code that runs on the Pi (the IBM 370 simulator and
BMMainframe's front end for it, `src/port/`), built as an ordinary program for
Linux or macOS, with a simulated display, sound, keyboard and SD
card in place of the Pi's. Because it's an ordinary program, **gdb, lldb,
strace and the rest work on it** as on any other program.

## What it can and can't show

It runs the mainframe with its disks, tapes, printers and terminals, the menu, and
BMMainframe's pacing and sound logic. A
problem in any of those usually shows up in it too.

It does **not** run the Pi side: the Circle kernel, the Pi's display and
sound drivers, USB, Wi-Fi and Circle's network stack, and the SD card
driver. And a PC is much faster than a Pi: the simulator says nothing about
whether a Pi keeps up (the menu's speed line, on the Pi, does).

So the simulator is the first place to look, and if a problem doesn't show
up there, the Pi's log (at the end of this page) is the next.

## Setting it up

You need a C compiler, `make`, `git`, `curl`, `unzip` and Python 3. No
Raspberry Pi toolchain is needed for the simulator.

**Linux** (Debian, Ubuntu, Raspberry Pi OS):

```
sudo apt install build-essential git curl unzip python3 gdb strace
```

**macOS**: install Xcode's command line tools (`xcode-select --install`),
which include `clang`, `make`, `git` and the `lldb` debugger.

Get the source, with zlib (a git submodule):

```
git clone https://github.com/jhonnaker1/bmmainframe
cd bmmainframe
git submodule update --init third_party/zlib
```

(`git clone --recursive` works too, but also fetches circle-stdlib, which
only the Pi build needs.)

Build and run the tests:

```
tools/hostsim/run_tests.sh
```

Without an operating system the tests IPL a disk made by
`tools/hostsim/make_test_disk.py`: a small program that shows what is typed. With
MVS 3.8j (a folder with its `.cnf` and disks, as on the card) it is
started, runs a job, writes and reads a tape, is shut down from the menu's command,
and TSO is logged on to from the screen and, by `tn3270_test.py`, over the network.
`BMMAINFRAME_TK5` does the same with a folder with TK5, and `tk5_net_test.py` uses its
web and FTP servers (on this computer only, at ports 28080, 22121 and 42000). The
disks aren't changed:

```
BMMAINFRAME_SYSTEM=~/mvs38j tools/hostsim/run_tests.sh
```

Each test runs in its own folder under `tools/hostsim/out/`, which stands in for
the SD card, with its log (`log.txt`) and screenshots (`.ppm`). The script's
`text` command prints the terminal's screen, and `wait` waits for a text on it.

`build/tapefile_test` tests the tape files; with `-d` it lists the blocks of one,
`-v` gives its volume serial and `-m FILE VOLSER` makes a new one. The script's `tape`
command mounts one, and `shutdown` shuts MVS down.

`build/tcpip_test` tests the calls of the programs' TCP/IP alone.

`build/headless` runs the mainframe and its terminals alone, by a script of its own
(see `headless.c`). It has what installing MVS from its tapes needs: `makedisk` makes a blank disk,
and `job` submits one, mounts the tapes it asks for and answers the usual questions.

## Using it live

```
tools/hostsim/live.sh
```

then open <http://127.0.0.1:8064/> in a browser. The terminal, sound and keyboard
are in the page, and Pause (or the page's Menu button) opens BMMainframe's menu
as on the Pi. The simulator's SD card is `tools/hostsim/out/live`, set up as the
Pi's. Give it a system's folder, which is linked into its `mainframe` folder; the
mainframe **writes to its disks**, so give it a copy:

```
tools/hostsim/live.sh /path/to/mvs38j
```

TN3270 programs can connect to 127.0.0.1, port 3270, with
`BMMAINFRAME_IP=127.0.0.1` set.

Options from `cmdline.txt` go in `BMMAINFRAME_CMDLINE`:

```
BMMAINFRAME_CMDLINE="volume=50" tools/hostsim/live.sh
```

Its messages (the same as the Pi's log) go to the
terminal. Ctrl+C stops it.

## Debugging it

### Where is it stuck? (gdb or lldb)

Start it live as above, get it into the state where it's stuck, and attach
a debugger to it from another terminal.

Linux:

```
sudo gdb -p $(pgrep -f build/bmmainframe_sim)
(gdb) thread apply all bt
```

macOS:

```
lldb -p $(pgrep -f build/bmmainframe_sim)
(lldb) thread backtrace all
```

The backtrace shows where each thread is, in BMMainframe's and the simulator's
source (the simulator is built with debugging information). When the
emulation is running normally, the main thread is somewhere under
`bmmainframe_main()`, in `sim_instr()` or waiting for the next frame
in `host_video_present()`. Type `continue` to let it go on, or `detach` and `quit` to leave it
running.

To run it under the debugger from the start instead, run it from its SD
card folder:

```
cd tools/hostsim/out/live
BMMAINFRAME_LIVE=8064 BMMAINFRAME_CMDLINE="root=." gdb ../../build/bmmainframe_sim
(gdb) run < /dev/null
```

and press Ctrl+C in gdb when it's stuck.

### Scripts

The simulator can also run a script of key presses, typing and
screenshots on its standard input, with time measured in frames, so that a
problem can be repeated exactly. For example:

```
cd tools/hostsim/out/live
printf '300 shot screen.ppm\n310 key 0x45 1\n312 key 0x45 0\n340 shot menu.ppm\n341 quit\n' |
    BMMAINFRAME_CMDLINE="root=." ../../build/bmmainframe_sim
```

saves the screen at frame 300, presses F12 (USB HID usage 0x45) and
saves the menu at frame 340. The commands are listed at the top of
`tools/hostsim/host_sim.c`, and `tools/hostsim/run_tests.sh` has many
examples.

Useful settings, as environment variables:

| Variable                        | Does                                                       |
|---------------------------------|------------------------------------------------------------|
| `BMMAINFRAME_CMDLINE`             | Options as in `cmdline.txt` (`root=.` is the SD card)      |
| `BMMAINFRAME_REFRESH`             | The display's refresh rate (default 60)                    |
| `BMMAINFRAME_SIM_RATE`            | The sound output's rate (48000 for a Pi 4 or 5's HDMI)     |
| `BMMAINFRAME_DISCARD`             | A folder the printers and punches go in; the disks aren't changed |
| `BMMAINFRAME_SIM_CACHE`           | Memory for the disks' tracks, in KB (262144; 0 for none). What is taken from it is always compared with the disk |
| `BMMAINFRAME_SIM_NET`             | Network connections get real time in a scripted run |
| `BMMAINFRAME_SIM_DATE`            | The date, in seconds since 1970 |
| `BMMAINFRAME_TRACE`               | What these simulated devices do (`DA,SCOML`), in `trace.txt`. It has to be built for it: `make -C tools/hostsim clean`, then `make -C tools/hostsim TRACE=1` |
| `BMMAINFRAME_IP`                  | Pretend the network is up with this address (from frame 100) |
| `BMMAINFRAME_WIFI`                | Pretend Wi-Fi is running, with a few networks to choose from |
| `BMMAINFRAME_REFRESH_LATER`       | Change the display's refresh rate to this at frame 30      |
| `BMMAINFRAME_USB`                 | USB sticks plugged in from the start (1 to 3): the folders `usb/`, `usb2/` and `usb3/`; the script's `usb` command plugs one in or pulls it out |
| `BMMAINFRAME_SOUND_MIN_MS`         | The board's shortest sound buffer, as the Pi 4 (32) and 5 (40) have |
| `BMMAINFRAME_SIM_TYPE_FRAMES`     | Frames each typed key is held (and then let go), 3 by default |

## On the Pi itself

On the Pi there is no debugger or strace, but there is a log. Add
`enable_logging=file` to the line in `cmdline.txt`, and BMMainframe writes
`bmmainframe.log` in the root of the SD card (and to the serial port: GPIO14
TX and GPIO15 RX at 115200 baud, for a USB serial adapter, which keeps
working even when the SD card doesn't).

What the log shows:

- The Pi, the display and sound, the system and its devices.
- If the emulation stops moving for 3 seconds, `Emulator has not moved for
  3 s; last seen:` and what it was doing. That line is the most useful one
  for a hang.

When something goes wrong, the most helpful report has:

1. What you did, step by step, and what happened.
2. The BMMainframe version and which Pi.
3. `bmmainframe.log` from the card, with `enable_logging=file` (taking the
   card out right after the problem; the log is written as it goes).
4. Your `cmdline.txt` and `bmmainframe.cfg` and the system's `.cnf`.
5. Which operating system it is, and what the console said.