# Setting up TK5

MVS 3.8j Turnkey 5 (TK5) is a ready made MVS system with TSO, ISPF, compilers and
many other programs, put together by Rob Prins from the work of many people. It is
the easiest way to have MVS on BMMainframe. It is made for the Hercules emulator on a
PC. **BMMainframe 0.2.0 and later use its compressed disks as they are**: there is nothing
to convert, and TK5 takes 0.3 GB on the card.

> **BMMainframe 0.1.0** can't read compressed disks. Update it, or do
> [Converting the disks](#converting-the-disks-for-bmmainframe-010) after step 1 and
> copy the folder that makes.

BMMainframe doesn't include TK5: you download it from its own site.

## What you need

- A Raspberry Pi 4 or 5 with BMMainframe on its SD card
  (see [INSTALLATION.md](INSTALLATION.md)): 2 GB free on it
- A computer, and about 2 GB free on it
- A card reader

## 1. Download TK5

Get the complete system, **mvs-tk5.zip** (about 470 MB), from
<https://www.prince-webdesign.nl/tk5>. The *TK5 Introduction and User Manual* there is
worth having too. The smaller update package is for those who already have TK5 and
isn't enough by itself.

Extract the zip. It makes a folder `mvs-tk5`.

If you have used this copy with Hercules, shut MVS down properly first. If you use
shadow files, they have to be merged into the disks in Hercules.

## 2. Copy it to the card

Make a folder `tk5` in the card's `mainframe` folder, and copy three folders from
`mvs-tk5` to it: `conf`, `local_conf` and `dasd`. It is 0.3 GB.

    mainframe/tk5/conf/tk5.cnf
    mainframe/tk5/local_conf/01
    mainframe/tk5/dasd/tk5res.390
    ...

The disks get longer as TK5 is used, so leave some space on the card. The folders for
what TK5 prints and punches (`prt`, `pch`, `log`) are made when it starts. Don't change
the `.cnf` files. Eject the card before you take it out.

If you converted TK5's disks for 0.1.0, they go on working, and what you saved in TK5 is
on them. To change to the compressed ones, copy these folders to a new folder, such as
`mainframe/tk5c`, and delete the old one when you no longer need what is on its disks.

If there are other systems on the card, choose TK5 with **Pause**, *Mainframe*,
*System*, or add `system=tk5` to the line in `cmdline.txt`.

## 3. Set the clock

With a network, MVS gets the right date and time by itself; without one, set
*Mainframe*, *Date without a Network*. TK5 adds an hour of its own to the time it is
given, so choose a *Network*, *Time Zone* one hour behind yours: UTC-6 if you are at
UTC-5.

See [Networking and the web UI](USER_GUIDE.md#networking-and-the-web-ui) for turning
the network on.

## 4. Start it

1. Switch the Pi on. The first screen is the operator's console.
2. At `IEA101A SPECIFY SYSTEM PARAMETERS`, press **Enter**.
3. Wait. TK5 starts everything by itself, in about two minutes, until the console says
   `TK5 system initialization complete`.

There are some messages about lines and networks that aren't active. That is normal
here: see [What doesn't work](#what-doesnt-work).

## 5. Log on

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

The operator's console can be used from another computer too, if you switch that on: see
[The console over the network](USER_GUIDE.md#the-console-over-the-network).

### The web and FTP servers

TK5 starts a web server and an FTP server by itself. From BMMainframe 0.3.0 on, with the
network on, they are at the Pi's address:

- **Web**: port 8080, as in `http://192.168.1.50:8080/`. It shows the pages in the
  file system TK5 mounts on `/www`. TK5's version of z/OSMF's interface (`/zosmf/...`),
  for programs, is at the same port
- **FTP**: port 2121, with a TSO user and password, as in
  `ftp ftp://HERC01@192.168.1.50:2121/`. It has data sets for folders:
  `cd 'SYS1.PARMLIB'`, `get IEASYS00`, and `put` to send one. Text is turned into
  EBCDIC and back in ASCII mode; use binary mode for load modules and tapes

**They start with the network, and everyone on it can log on with the passwords above:**
change those, or switch *Network*, *TCP/IP for Programs* off. FTP sends passwords as they
are, so don't let either port be reached from the internet.

## Jobs over the network

TK5's card reader takes jobs from other computers at port 3505. Send a text file with
the job, from a Mac or Linux:

```
nc 192.168.1.50 3505 < job.jcl
```

(With some versions of `nc`, add `-N`, so that it stops at the end of the file.) A
connection is a deck, which goes in the reader when it is closed. Decks wait for the ones
before, up to 8. One that breaks off isn't used, and one longer than 16 MB isn't taken.

**There is no password on the port: everyone on your network can send jobs**, which MVS
then checks as it does any other. *Network*, *Jobs over the Network* switches it off.
TK5's second reader, port 3506, is only for programs on the same computer, so
BMMainframe doesn't open it.

## 6. Shut it down

**Always shut MVS down before you switch the Pi off.** Log off from TSO, then choose
**Pause**, *Shut Down*, *Shut MVS Down, then Power Off*. It takes one to two minutes.
If TK5 is still starting, BMMainframe waits for that to end first.

[MAINFRAMES.txt](MAINFRAMES.txt) has the commands to do it by hand.

## What doesn't work

- TK5's FTP and web servers before BMMainframe 0.3.0, and programs that use UDP
- Card readers that take jobs over the network (port 3505) before BMMainframe 0.4.0, and
  the one for programs on the same computer (port 3506)
- Communications controllers (3705, 2703), links between two systems, and TCAM's
  terminals
- 3287 terminal printers
- Commands that a job gives to Hercules, but for `devlist`, and `devinit` for tapes, card
  readers, printers and punches: see [MAINFRAMES.txt](MAINFRAMES.txt)

## Converting the disks, for BMMainframe 0.1.0

TK5's 15 disks are compressed (CCKD), and version 0.1.0 reads uncompressed ones (CKD). That
takes 13 GB on the computer, and a card of 16 GB or larger.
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

## If something is wrong

| What you see | What to do |
|---|---|
| No system is found | `tk5.cnf` has to be at `mainframe/tk5/conf/tk5.cnf`, not a folder deeper |
| A disk is off | **Pause**, *Mainframe*, *Devices* says why. Usually its file is missing, or BMMainframe is 0.1.0 and it is still compressed |
| `dasdcopy` isn't found | You aren't in the `mvs-tk5` folder, or in Windows it is PowerShell and not the Command Prompt |
| `$HASP190` on the console, about a printer's setup | The 3211 printer asks this for each new form: `$s prt3` goes on |
| MVS's time is an hour ahead | [Set the clock](#3-set-the-clock), then start MVS again |

## What was tested

TK5 Update 6 (30 November 2026), from the zip above, with its disks as they are and
converted with the macOS steps on this page. Both started, ran jobs, used tapes and shut
down in BMMainframe's [PC simulator](SIMULATOR.md). It also starts and shuts down on a
Raspberry Pi 5 with its disks as they are, and runs on a Pi 5 and a Pi 4 with converted
ones. The Windows and Linux commands use the programs that come with TK5 but haven't been
tried: if one doesn't work, please [say so](https://github.com/jhonnaker1/bmmainframe/issues).
