# Setting up TK5

MVS 3.8j Turnkey 5 (TK5) is a ready made MVS system with TSO, ISPF, compilers and
many other programs, put together by Rob Prins from the work of many people. It is
the easiest way to have MVS on BMMainframe. It is made for the Hercules emulator on a
PC, so its disks have to be converted once, on a computer. That takes a few minutes.

BMMainframe doesn't include TK5: you download it from its own site.

## What you need

- A Raspberry Pi 4 or 5 with BMMainframe on its SD card
  (see [INSTALLATION.md](INSTALLATION.md)), 16 GB or larger
- A computer with Windows, Linux or macOS, and about 13 GB free on it
- A card reader

## 1. Download TK5

Get the complete system, **mvs-tk5.zip** (about 470 MB), from
<https://www.prince-webdesign.nl/tk5>. The *TK5 Introduction and User Manual* there is
worth having too. The smaller update package is for those who already have TK5 and
isn't enough by itself.

Extract the zip. It makes a folder `mvs-tk5`.

If you have used this copy with Hercules, shut MVS down properly first. If you use
shadow files, they have to be merged into the disks in Hercules.

## 2. Convert the disks

TK5's 15 disks are compressed (CCKD), and BMMainframe reads uncompressed ones (CKD).
The program for it, `dasdcopy`, is part of Hercules, and TK5 has it for Windows and
Linux. The commands below leave the original disks as they are, and put the converted
ones in a new folder `tk5`, next to `mvs-tk5`.

### Windows

Open a Command Prompt (not PowerShell) in the `mvs-tk5` folder:

```bat
mkdir ..\tk5\dasd
for %f in (dasd\*.1* dasd\*.2* dasd\*.3*) do hercules\windows\64\dasdcopy -q -o CKD %f ..\tk5\%f
xcopy /e /i conf ..\tk5\conf
xcopy /e /i local_conf ..\tk5\local_conf
```

### macOS

Install Hercules with [Homebrew](https://brew.sh), then use the Terminal in the
`mvs-tk5` folder:

```sh
brew install hercules
mkdir -p ../tk5/dasd
for d in dasd/*.[0-9]*; do dasdcopy -q -o CKD "$d" "../tk5/$d"; done
cp -R conf local_conf ../tk5/
```

### Linux (64-bit PC)

In a terminal in the `mvs-tk5` folder:

```sh
export LD_LIBRARY_PATH=$PWD/hercules/linux/64/lib:$PWD/hercules/linux/64/lib/hercules
chmod +x hercules/linux/64/bin/dasdcopy
mkdir -p ../tk5/dasd
for d in dasd/*.[0-9]*; do hercules/linux/64/bin/dasdcopy -q -o CKD "$d" "../tk5/$d"; done
cp -R conf local_conf ../tk5/
```

### Check it

`dasdcopy` writes a dozen lines for each disk. `DASD operation completed` at the end is
what counts; the warning `Maximum cylinders supported is 65536` means nothing here.

`tk5/dasd` should have 15 files, 12 GB together:

| Files | Size of each |
|---|---|
| `tk5res.390`, `tk5cat.391`, `tk5dlb.392`, `tk5001.298`, `tk5002.299`, `tso001.190`, `tso002.191`, `tso003.192`, `work01.290`, `work02.291`, `work03.292`, `work04.293` | about 950 MB |
| `int001.380` | about 630 MB |
| `page00.248`, `spool0.249` | about 325 MB |

A file that is much smaller is still compressed.

## 3. Copy it to the card

Copy the whole `tk5` folder into the card's `mainframe` folder:

    mainframe/tk5/conf/tk5.cnf
    mainframe/tk5/local_conf/01
    mainframe/tk5/dasd/tk5res.390
    ...

This takes a while: it is 12 GB. The folders for what TK5 prints and punches (`prt`,
`pch`, `log`) are made when it starts. Don't change the `.cnf` files. Eject the card
before you take it out.

If there are other systems on the card, choose TK5 with **Pause**, *Mainframe*,
*System*, or add `system=tk5` to the line in `cmdline.txt`.

## 4. Set the clock

With a network, MVS gets the right date and time by itself; without one, set
*Mainframe*, *Date without a Network*. TK5 adds an hour of its own to the time it is
given, so choose a *Network*, *Time Zone* one hour behind yours: UTC-6 if you are at
UTC-5.

See [Networking and the web UI](USER_GUIDE.md#networking-and-the-web-ui) for turning
the network on.

## 5. Start it

1. Switch the Pi on. The first screen is the operator's console.
2. At `IEA101A SPECIFY SYSTEM PARAMETERS`, press **Enter**.
3. Wait. TK5 starts everything by itself, in about two minutes, until the console says
   `TK5 system initialization complete`.

There are some messages about lines and networks that aren't active, and TK5's web and
FTP servers end soon after they start. That is normal here: see
[What doesn't work](#what-doesnt-work).

## 6. Log on

Press **Ctrl+F2** for the first TSO terminal. Ctrl+F3 and Ctrl+F4 are two more, and
Ctrl+F1 goes back to the console.

TK5's manual gives these users. HERC01 and HERC02 may do everything, HERC03 and HERC04
are ordinary users:

| User | Password |
|---|---|
| `HERC01`, `HERC02` | `CUL8TR` |
| `HERC03`, `HERC04` | `PASS4U` |

Everyone knows these passwords: change them if others can reach your network.

`READY` appears twice before the ISPF menu. Press **Enter** at each; a command typed
there can get lost. To log off, leave the menus with **F3** and type `logoff` at
`READY`.

To run a job, put a `.jcl` file in the card's `jobs` folder, and choose **Pause**,
*Put a Job in the Card Reader*. What it prints is in `mainframe/tk5/prt` on the card.

With the network on, up to four more people can use TK5 with a TN3270 program: see
[Terminals over the network](USER_GUIDE.md#terminals-over-the-network).

## 7. Shut it down

**Always shut MVS down before you switch the Pi off.** Log off from TSO, then choose
**Pause**, *Shut Down*, *Shut MVS Down, then Power Off*. It takes one to two minutes.
If TK5 is still starting, BMMainframe waits for that to end first.

[MAINFRAMES.txt](MAINFRAMES.txt) has the commands to do it by hand.

## What doesn't work

- TK5's FTP and web servers, and other programs that use TCP/IP: they need an
  instruction that only Hercules has
- Card readers that take jobs over the network (ports 3505 and 3506)
- Communications controllers (3705, 2703), links between two systems, and TCAM's
  terminals
- 3287 terminal printers
- Commands that a job gives to Hercules, to mount a tape for example: use
  **Pause**, *Tape Drives*

## If something is wrong

| What you see | What to do |
|---|---|
| No system is found | `tk5.cnf` has to be at `mainframe/tk5/conf/tk5.cnf`, not a folder deeper |
| A disk is off | **Pause**, *Mainframe*, *Devices* says why. Usually it is still compressed, or its file is missing |
| `dasdcopy` isn't found | You aren't in the `mvs-tk5` folder, or in Windows it is PowerShell and not the Command Prompt |
| `$HASP190` on the console, about a printer's setup | The 3211 printer asks this for each new form: `$s prt3` goes on |
| MVS's time is an hour ahead | [Set the clock](#4-set-the-clock), then start MVS again |

## What was tested

TK5 Update 6 (30 November 2026), from the zip above. Its disks were converted with the
macOS steps on this page, and the result started, ran jobs, used tapes and shut down in
BMMainframe's [PC simulator](SIMULATOR.md). TK5 also runs on a Raspberry Pi 5 and a
Pi 4. The Windows and Linux commands use the programs that come with TK5 but haven't
been tried: if one doesn't work, please
[say so](https://github.com/jhonnaker1/bmmainframe/issues).
