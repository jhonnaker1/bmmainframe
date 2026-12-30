# BMMainframe User Guide

BMMainframe turns a Raspberry Pi into an IBM System/370 mainframe with its 3270
terminals. It runs on the bare hardware, so the mainframe is there a few seconds
after power on; its operating system takes a few minutes to come up, as it always
did.

## The SD card

| File or folder   | What it is                                                  |
|------------------|-------------------------------------------------------------|
| `kernel_2712.img`, `kernel8-rpi4.img` | BMMainframe for the Pi 5, 500 and 500+, and for the Pi 4 and 400 |
| `bootcode.bin`, `start4.elf`, `*.dtb`, `overlays/` and others | Raspberry Pi firmware |
| `config.txt`     | Raspberry Pi firmware settings: the display mode            |
| `cmdline.txt`    | BMMainframe's options (see Options)                         |
| `bmmainframe.cfg` | Settings changed in BMMainframe's menu (written by BMMainframe) |
| `mainframe/`     | The operating systems, a folder for each (see Systems)      |
| `jobs/`          | Jobs: JCL files (`.jcl`, `.job`)                            |
| `screencaptures/` | Screen captures (made with the first one)                  |
| `profiles/`      | Profiles (made with the first one)                          |
| `bmmainframe-manifest.txt` | What each release's files are, for the updater (see [UPDATER.md](UPDATER.md)) |
| `backup/`        | What the updater replaced                                   |
| `firmware/`      | Wi-Fi firmware                                              |
| `licenses/`      | The licences of the software in BMMainframe                 |

## Systems

A system is a folder in the card's `mainframe` folder: a Hercules configuration
file (`.cnf`), in it or in a `conf` folder in it, and its disks. See
[MAINFRAMES.txt](MAINFRAMES.txt) for what to get and what works.

In `cmdline.txt`, `system=` with the folder's name does it too. If there are
several `.cnf` files, the one with `MAINSIZE` in it is the system's.

The first system on the card is used, until *Mainframe*, *System* in the menu
chooses another. Of the configuration BMMainframe uses `MAINSIZE` (up to 16 MB),
`CPUSERIAL` and the devices, with their files, `INCLUDE` and variables
(`${NAME:=value}`); the rest is for Hercules.
*Mainframe*, *Devices* lists the devices and says why one is off.

## IPL

An IPL (initial program load) starts the operating system from a disk. It
happens by itself at power on. In the menu under *Mainframe*:

- **IPL** does it again, and **IPL from** chooses the disk: normally the first
  one of the configuration
- **IPL at Power On** can be switched off
- **Date without a Network**: the mainframe takes the date and time at IPL. With
  a network BMMainframe waits up to half a minute for it. Without one, set it
  here. The time is local time by *Network*, *Time Zone*. A system can add a
  time zone of its own: TK5 is an hour ahead, so choose one an hour behind
  yours for it
- **Interrupt Key** and **Switch Off and On** are the ones on the panel

The first terminal is then the operator's console. What MVS asks depends on the
system; common ones:

| MVS says                               | Answer                          |
|----------------------------------------|---------------------------------|
| `IEA101A SPECIFY SYSTEM PARAMETERS`    | Enter                           |
| `$HASP426 SPECIFY OPTIONS`             | `r 0,noreq` (the number it gave) |
| `$HASP099 ALL AVAILABLE FUNCTIONS COMPLETE` | It is up. `s net` starts the terminals (VTAM), if it doesn't by itself |

### Shutting down

**Shut the operating system down before switching the Pi off.** Log all users off,
then choose *Shut Down* in the menu, and *Shut MVS Down, then Power Off*. Or
*Mainframe*, *Shut Down the System (MVS)*, to only stop MVS.

BMMainframe types the commands on the operator's console, each when the one before
is done, and says when the system is down. It takes about a minute, or a few on a
Pi. If something still runs, it says so and stops: end that, and choose it again.
Choosing it while it works stops the typing. It knows MVS 3.8j with JES2, TSO and
VTAM, and TK4-'s and TK5's own way.

By hand: stop what runs (`p tso`, `z net,quick`), then `$p jes2`, and when that has
ended, `z eod` and `quiesce`. *Shut Down*, *Power Off Now* then makes the Pi safe to
switch off. If the power goes without it, what the mainframe wrote is on the card up
to the last second, but the system will find things half done.

A disk of the configuration whose file isn't there can be made: *Mainframe*,
*Devices*, and Enter on it. It asks for the volume serial. It is a blank disk, which
the operating system has to initialize; see
[INSTALLING_MVS.md](INSTALLING_MVS.md) for building MVS from its tapes.

The disks' tracks that were used are kept in the Pi's memory, up to 1 GB, so what was
read once isn't read from the card again. What is written always goes to the card.

When the operating system stops the processor, the status line shows the *wait
state code*, which its manuals explain.

## The terminals

Four 3270 terminals are on the screen, one at a time; **Ctrl+F1** to **Ctrl+F4**
switch between them (and further to the typewriters, if there are any). They are the configuration's first four 3270s: the first is
usually the operator's console, the others are for TSO. The rest, up to eight in
all, are for the network (see [Terminals over the
network](#terminals-over-the-network)).

The line at the bottom is the terminal's status line: whether the mainframe is
busy with what you sent (the clock) or the cursor is where you can't type,
insert mode, which terminal it is, and a light while a disk is used. If the
keyboard is locked, **Esc** resets it.

*Terminal and Keys*, *Colours*: a 3278's green, a 3279's colours, amber or white.

### The typewriter

A system's 1052 or 3215, the operator's typewriter, is a terminal after the 3270s: with
four of them it is **Ctrl+F5**. In a system without a 3270, as when MVS is installed, it
is the first one and the console. Its last 22 lines are shown, and what is typed goes in
the two lines at the bottom. **Enter** sends it, also when nothing was asked, and with
nothing typed it is the Request key. **Clear** cancels an answer.

### Keys

The keyboard is an American one's, with these:

| PC key                    | 3270                                          |
|---------------------------|-----------------------------------------------|
| Enter                     | Enter                                         |
| Shift+Enter               | New line                                      |
| F1 to F12                 | PF1 to PF12                                   |
| Shift+F1 to F12           | PF13 to PF24                                  |
| Alt+1, Alt+2, Alt+3       | PA1, PA2, PA3                                 |
| Page Up, Page Down        | PA1, PA2                                      |
| Alt+C, Scroll Lock        | Clear                                         |
| Esc                       | Reset                                         |
| End                       | Erase to the end of the field                 |
| Shift+End, Ctrl+End       | Erase input                                   |
| Tab, Shift+Tab, Home      | Next field, field before, first field         |
| Insert, Delete, Backspace | Insert mode, delete, back and delete          |
| Shift+6                   | The not sign, ¬                               |
| Alt+4                     | The cent sign, ¢                              |
| Ctrl+F1 to Ctrl+F6        | Terminal 1 to 4, then the typewriters         |
| Pause, Ctrl+F12           | BMMainframe's menu                            |
| Print Screen, Ctrl+Shift+F12 | Save a screen capture                      |

You can go on typing while the mainframe is busy: it is kept and typed when the
keyboard is free.

A screen capture is a PNG of the terminal in the card's `screencaptures` folder.
The files are numbered, have the system's name, and are never overwritten.

## Jobs and printing

*Put a Job in the Card Reader* in the menu takes a text file from the card's
`jobs` folder, or a USB stick, and puts it in the first card reader; the system
reads it at once. The web UI's Files page does the same, and can edit jobs too.
Several wait for each other. A system can have a reader that takes jobs over the
network too, as TK5 has: see [INSTALLING_TK5.md](INSTALLING_TK5.md#jobs-over-the-network).
Lines longer than 80 characters are cut off. A reader
whose file is in the configuration has those cards in it at power on.

What the mainframe prints or punches is added to the files the configuration
names, in the system's folder: plain text, to download with the web UI.

## USB sticks

Up to three USB sticks (exFAT, FAT32 or FAT16) can be plugged in. While one is,
the card's top folder in the menu's file browser has a folder for it: **USB:**,
**USB2:** and **USB3:**. Use them for jobs; a system belongs on the card, as a
stick can be pulled out while the mainframe is using its disks.

## Tapes

Tapes are Hercules's `.het` and `.aws` files, in the card's `tapes` folder or on a
USB stick. *Tape Drives* in the menu has the drives of the system's configuration:

- **Mount a Tape**: when MVS asks for one (`IEF233A M 480,PTFS20`: the drive and the
  tape), or before the job
- **Make a New Tape**: an empty one, with the volume serial you give it (up to 6
  letters and digits)
- **Write Ring**: tapes can only be written on with it, as real ones, and it is off
  until you put it on. It counts from the next tape mounted. MVS asks for it with
  `IEC509A F`
- **Unmount**: MVS takes a tape off itself when it is done with it

A job can do it itself, with Hercules's command `devinit 480 NAME.aws`: see
[MAINFRAMES.txt](MAINFRAMES.txt), which also has the commands for card readers and
printers.

In the web UI's Files page, clicking a tape mounts it on an empty drive, without a
write ring. A system whose installation starts from a tape can be IPLed from it:
*Mainframe*, *IPL from*. An IPL doesn't rewind the tape; mounting it again does.
[MAINFRAMES.txt](MAINFRAMES.txt) has the configuration
file's lines for drives.

## Profiles

A profile has a system, the disk it is IPLed from, whether it is at power on, the
date and the terminal's colours. The rest of the settings are the same in all.

Without any there is just Main, the settings in `bmmainframe.cfg`. *Profiles* in the
menu has:

- **Switch to**: the mainframe is switched off and starts as the other profile,
  and does at the next power on too. Shut the running system down first
- **New from the Settings Now**: a new profile with the settings as they are,
  which it goes on running as
- **Rename This Profile** and **Delete a Profile**: Main and the running one
  can't be deleted. A profile only knows where a system is: its files are kept

The web UI's Profiles page does the same. On the card a profile is a folder in
`profiles`, with its settings in a `bmmainframe.cfg` of its own, and
`profiles/active.txt` says which one starts. If that one can't be read, Main starts
and says so.

## The menu

**Pause** (or Ctrl+F12, or a gamepad's Home) opens the menu; the mainframe goes on
running behind it. The arrow keys move, **Enter** chooses, **Esc** goes back.

| Item          | What it has |
|---------------|-------------|
| Put a Job in the Card Reader | Choose a JCL file |
| Tape Drives   | Mount a tape, make a new one, the write ring |
| Mainframe     | IPL, shutting MVS down, the system, the date, the devices and blank disks, switching off and on |
| Terminal and Keys | Which terminal is shown, colours, Clear, PA1 and PA2, the keys |
| Profiles      | More than one mainframe on the card |
| Video         | Screen size, resolution, CRT effect, smooth scaling, the disk light |
| Sound         | Volume (the terminal's alarm), HDMI or the headphone jack |
| Network       | Ethernet or Wi-Fi, the web UI, the clock, 3270 terminals |
| About         | Versions, the display |

The last line shows how fast the mainframe runs, in millions of instructions a
second, and how busy it is.

## Display

A terminal has 24 lines of 80 characters, drawn at 720x480 and scaled to a 4:3
picture. *Smooth Scaling* is on, as it reads better; *CRT Effect* adds scanlines. If
your TV cuts off the edges, make *Screen Size* smaller.

## Networking and the web UI

BMMainframe can join your network over Ethernet or Wi-Fi and serve a web page
for managing the SD card from any browser on the same network, so files can
be copied to and from the Pi without taking the card out. It is the web UI
from BMC64.

Turn it on in the menu's *Network*. For Ethernet, set *Network* to Ethernet
and reboot. For Wi-Fi, choose *Scan for Wi-Fi Networks*: the first time,
it offers to switch Wi-Fi on and reboot; after that it lists the networks
it can hear, strongest first. Pick yours: it fills in *Wi-Fi Network*, and
if the network needs a password, *Wi-Fi Password* is next. Then reboot.
Set *Wi-Fi Country* to your two letter country code too; it decides which
channels are allowed. A hidden network can be typed in under *Wi-Fi
Network* instead. Or, in `cmdline.txt` (on the same single line as the
other options):

- Ethernet: `network=ethernet`
- Wi-Fi: `network=wifi`, and copy `wpa_supplicant.conf.example` to
  `wpa_supplicant.conf` in the root of the card with your network's name,
  password and country.

Wi-Fi needs the files in the `firmware` folder, which `build_sdcard.sh` puts
there.

Once the Pi has an address, it is shown at the bottom of the screen for a
few seconds (`Web UI: http://192.168.1.50/`) and written to the log.
Open that address in a browser.

The web UI has:

- **Dashboard**: the Pi's model, address, uptime, temperature, power and
  throttling warnings and free space on the card. Buttons to **IPL**
  the mainframe again, **Reboot** BMMainframe, **Shut
  Down** (the Pi halts; switch it off, then on again to restart; a Pi 400
  switches itself off, and its power key starts it again), and **Disable
  Web UI** until the next reboot. *Devices* lists the
  mainframe's devices and their files.
- **Profiles**: switch to another profile, make a new one,
  rename and delete them (see [Profiles](#profiles)).
- **Screen Captures**: the pictures Print Screen and the Dashboard's **Take
  Screen Capture** saved, as a list or a gallery: view, download or delete
  them.
- **Update**: installs a BMMainframe release zip that you downloaded (see
  [UPDATER.md](UPDATER.md)).
- **Files**: browse the SD card and USB sticks (a button for each drive
  while a stick is plugged in; reload the page after plugging one in);
  upload (or drag and drop) files into a folder, download, rename, delete,
  and create folders. Clicking a job (`.jcl`) puts it
  in the card reader; clicking a tape (`.het`, `.aws`) mounts it;
  clicking a configuration (`.cnf`) runs that system. Don't
  replace a disk image the mainframe is using.
  Jobs, `.cnf` files, `cmdline.txt`, `config.txt`, `bmmainframe.cfg` and
  `wpa_supplicant.conf` can be **edited** in the browser; changes of the last four take
  effect after a reboot, and the previous version is kept as `.bak`.

Uploads can't overwrite `cmdline.txt`, `config.txt` or `wpa_supplicant.conf`
(edit them instead), or anything in `firmware`. Everything else, including
the kernels, can be replaced, so a new build of BMMainframe can be uploaded and
started with **Reboot**. A mistake in `cmdline.txt` or `config.txt` can stop
the Pi starting, and then needs the card in a computer (the `.bak` copy
makes that easy).

The web UI is open to anyone on your network. To protect it with a PIN, set
`webui_pin=1234` in `cmdline.txt`; the browser then asks for a user name
(anything) and the PIN. To network without the web UI, set `webui=0`.

The network also sets the Pi's clock, which the mainframe takes its time from at
IPL. Set `timezone` to your offset from UTC in minutes, for
example `timezone=600` for UTC+10. The menu's *Network* shows the time next
to *Sync Time Now*, or *Not set* until the network has given it. BMMainframe
asks every 15 minutes, or 5 minutes after it got no answer; *Sync Time Now*
asks at once.

## Terminals over the network

With networking on, TN3270 programs such as [x3270](https://x3270.bgp.nu), c3270 or
wc3270 connect to the Pi's address at port 3270 and get the configuration's fifth
to eighth 3270. *Network*, *3270 Terminals* switches this off, and *3270 Port* is the
port. There is no encryption and no password but the operating system's: use it
only on a network you trust.

Start the system on the Pi's own console as usual; people can connect whenever it
is up, and the terminals on the screen go on working beside them. The system has to
know a terminal is there. On MVS, once VTAM has started, the operator types
`v net,act,id=cuu403` to activate terminal 403, if that is its name there (many
systems start only the first few), and the same for 404, 405 and 406. Once after each
IPL is enough, whether anyone is connected yet or not.

**Press Enter if there is no logon screen.** MVS doesn't notice by itself that
someone has connected to a terminal it already knew.

If a connection is lost during a TSO session, MVS keeps the session for a while and
gives the next one to connect a logon screen, not the session. To go back to it, log
on with `reconnect`, as in `logon hmvs01 reconnect`, then press Enter.

To leave more terminals to the network, set `screen_terminals=2` in `cmdline.txt`:
then only the first two are on the screen. To have none on the network, switch *3270
Terminals* off, or leave networking off: the terminals on the screen don't need it.

## The console over the network

The operator's console, the first terminal on the Pi's screen, can be used from another
computer at the same time: *Network*, *Console over the Network*, then *Reboot Now*. Connect
a TN3270 program to port 3271 instead of 3270:

    c3270 192.168.1.50:3271

Both show the same screen, and commands can be given on either, from the first question
at IPL to shutting down. What you type in one is seen in the other once you press Enter;
what is typed on the Pi is seen at once. It is one console with one line to type in, so
take turns: Enter on one clears what is half typed on the others. A message that comes
doesn't. Up to four programs can be connected; closing one changes nothing for the
mainframe.

**The console has no password: everyone on your network can give commands there, and shut
the system down.** It is off until you switch it on. Use it only on a network you trust.

It needs a terminal on the Pi's screen (not `screen_terminals=0`). `console_port` in
`cmdline.txt` changes its port.

## TCP/IP for the mainframe's programs

MVS 3.8j has no TCP/IP of its own. Hercules has an instruction by which programs use
the network of the computer it runs on, and BMMainframe has it too, so programs made
for it work at the Pi's address: TK5's web and FTP servers, for example (see
[INSTALLING_TK5.md](INSTALLING_TK5.md#the-web-and-ftp-servers)). They can listen for
connections and make their own, up to 32 at a time.

- Port 80 is the web UI's, 3270 the terminals', and 3271 the console's if that is on: a
  program can't have those
- TCP only, not UDP, and a program can't connect to the Pi's own address
- A program that starts before the network is up is reachable once it is
- An IPL closes all connections

**What a program offers, everyone on your network can reach**, with no protection but
the program's own. *Network*, *TCP/IP for Programs* switches it all off.

## Options

`cmdline.txt` is a single line of `name=value` options separated by spaces.
BMMainframe's menu saves the options it changes to `bmmainframe.cfg`, one
`name=value` per line, and those win over `cmdline.txt`. Either file can be
edited from the web UI.

| Option              | Values                       | Default  | What it does |
|---------------------|------------------------------|----------|--------------|
| `system`            | path of a `.cnf`             | the first on the card | The system (Mainframe, System) |
| `ipl`               | address, as `150`            | the configuration's | The disk to IPL from (Mainframe, IPL from) |
| `autoipl`           | `0`, `1`                     | `1`      | IPL at power on |
| `date`              | `YYYY-MM-DD HH:MM`           | none     | The date without a network, in `bmmainframe.cfg` (Mainframe, Date without a Network) |
| `screen_terminals`  | 0 to 4                       | `4`      | How many of the terminals are on the screen; the network gets the rest |
| `tn3270`            | `0`, `1`                     | `1`      | Terminals over the network (Network, 3270 Terminals) |
| `tn3270_port`       | 1 to 65535                   | `3270`   | Their port |
| `tcpip`             | `0`, `1`                     | `1`      | TCP/IP for the mainframe's programs (Network, TCP/IP for Programs) |
| `cardport`          | `0`, `1`                     | `1`      | Card readers on the network (Network, Jobs over the Network) |
| `console`           | `0`, `1`                     | `0`      | The operator's console on the network too, without a password (Network, Console over the Network) |
| `console_port`      | 1 to 65535                   | `3271`   | Its port |
| `aspect`            | number                       | `1.0`    | Multiplies the width of the picture |
| `disk_activity`     | `0`, `1`                     | `1`      | The disk light (Video, Show Disk Activity) |
| `scale`             | 0.1 to 1.0                   | `1.0`    | Height of the picture as a fraction of the screen (Video, Screen Size; less for a TV that cuts off the edges) |
| `smooth`            | `0`, `1`                     | `1`      | Bilinear filtering instead of sharp pixels |
| `crt_shader`        | `0`, `1`                     | `0`      | CRT look (scanlines) from BMC64 |
| `crt_curvature`     | `0`, `1`                     | `0`      | With `crt_shader`, a curved screen |
| `crt_gpu`           | `0`, `1`                     | `1`      | Pi 4 and 5: the 3D GPU draws the smooth and CRT pictures; `0` has the ARM draw them (see [PI4.md](PI4.md)) |
| `resolution`        | `auto`, `1920x1080`, `1280x720` | `auto` | Pi 5 only, with `video_driver=kms`: the display's resolution; `auto` keeps the one the firmware chose (the Pi 5's firmware ignores `hdmi_mode`) |
| `video_driver`      | `kms`, `hvs`, `firmware`     | `kms`    | Pi 4 and 5: `kms` sets the display's mode; `hvs` leaves the one set in `config.txt`; `firmware` uses the firmware's framebuffer, if the others give trouble (see [PI4.md](PI4.md) and [PI5.md](PI5.md)) |
| `palette`           | `0` to `3`                   | `0`      | The terminal's colours: green, a 3279's, amber, white |
| `volume`            | 0 to 100                     | `100`    | Sound volume |
| `sound`             | `0`, `1`                     | `1`      | Sound |
| `audio_out`         | `auto`, `hdmi`, `headphones` | `auto`   | Where the sound goes (`auto`: HDMI, or the headphone jack if the display takes no sound) |
| `audio_buffer_ms`   | 20 to 500                    | `60`     | Sound buffer; raise it if the sound breaks up (at least 40 on the Pi 5 and 32 on the Pi 4: a shorter one is raised to that, as their HDMI sound takes whole blocks) |
| `task_time_us`      | microseconds                 | `1000` (Pi 4 and 5), `0` (older) | The least time the network, Wi-Fi and the web UI get each frame; `0` is one turn a frame |
| `enable_logging`    | `off`, `uart`, `file`        | `off`    | Where the log goes (see Logging) |
| `network`           | `off`, `ethernet`, `wifi`    | `off`    | Networking (see Networking and the web UI) |
| `webui`             | `0`, `1`                     | `1`      | Web UI when networking is on |
| `webui_pin`         | digits                       | none     | PIN for the web UI |
| `timezone`          | minutes east of UTC          | `0`      | Time zone for the network clock |
| `usbpowerdelay`     | milliseconds                 | Circle's | Circle: wait for USB devices to power up (by default 300 ms, 510 ms behind a hub) |

## Logging

BMMainframe logs what it is doing, which helps when something doesn't work:
the version, the display and sound set up, the system and its
devices, devices coming and going, and network status. Choose where it goes with `enable_logging` in
`cmdline.txt`:

- **Off** (the default, also when `enable_logging` isn't set): no log.
- **UART**: the serial port, GPIO14 TX and GPIO15 RX at 115200 baud
  (all boards, the Pi 5 too). Needs a USB serial adapter.
- **File**: the serial port, and `bmmainframe.log` in the root of the SD
  card. The file starts with what was logged since boot, is written to the
  card every few seconds (and is complete after a crash, a hang or
  switching off), and starts again at boot once it is over 1 MB. Download
  it from the web UI's file manager to send with a bug report. Writing it
  costs a little time, so switch it off once you have what you need.

## Troubleshooting

**"There is no system in the card's mainframe folder"**: a system is a folder in
`mainframe` with a `.cnf` in it, or in its `conf` folder (see Systems).

**A disk is off: "compressed: convert it"**: BMMainframe 0.1.0 doesn't read compressed
disks. Use a newer version, or convert it (see [MAINFRAMES.txt](MAINFRAMES.txt)).

**A disk is off: "compressed, and damaged"**: check a copy of it on a computer, with
Hercules's `cckdcdsk -f -3`.

**The IPL stops with a wait state, or nothing appears**: look at *Mainframe*,
*Devices* for a disk the system needs that is off, and at *IPL from*. Before
the console works, MVS shows trouble only as a wait state code.

**The keyboard does nothing**: **Esc** resets the terminal. If the status line shows
the clock, the mainframe hasn't answered yet.

**A terminal over the network stays empty**: press Enter. If it still is, activate
it on the console (see Terminals over the network).

**No picture**: uncomment `hdmi_safe=1` in `config.txt`. If that works, your
display doesn't accept 720p at 60 Hz; try another `hdmi_mode`.

**The TV cuts off the edges**: make *Video*, *Screen Size* smaller, or turn
overscan off on the TV ("Just Scan", "Screen Fit" or "1:1").

**The keys type the wrong characters**: the keyboard map is for a US layout.

**Keyboard not working**: unplug it and plug it in again. Some keyboards need a
longer `usbpowerdelay` (add `usbpowerdelay=1000` to `cmdline.txt`).
