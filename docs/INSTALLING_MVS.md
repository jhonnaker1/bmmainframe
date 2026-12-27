# Installing MVS 3.8j from its tapes

MVS can be installed on BMMainframe as it was on a real System/370: from IBM's
starter tapes, with the operator's typewriter, a card reader and blank disks. This
page has the whole way, from empty disks to a system that runs jobs.

**You don't have to do this to use MVS.** Ready made systems work, and so does one
built with Hercules on a PC, which is much faster; see
[MAINFRAMES.txt](MAINFRAMES.txt). This is for those who want to do it.

The jobs and most of the method are Jay Moseley's, whose [instructions for building
MVS 3.8j](https://www.jaymoseley.com/hercules/) explain what each job does and why.
Read them beside this page: it only says what to do differently here.

## What was tested

The steps up to [the first start](#6-the-first-start-of-the-new-system) were done with
BMMainframe's [PC simulator](SIMULATOR.md), which runs the same emulator, and compared
with an installation of the same files on Hercules:

- the two restored starter disks are the same, byte for byte, but for a serial number
  that Hercules gives the drive
- all 29 steps that build the distribution libraries, and all 353 steps of the system
  generation, end with the same completion codes
- the new system starts, runs a job, prints and shuts down

The system generation was done from distribution libraries built with Hercules, and
twice more with nothing but disks made in BMMainframe. **It hasn't been done on a Pi yet**, where only running a finished
system was. The whole installation takes some 60 thousand million instructions: at a
guess one and a half to two hours of work for a Pi 5, and several for a Pi 4, besides
yours.

## What you need

- From Jay Moseley's site, the starter system tapes, the distribution tapes, the
  installation resources (the `conf`, `jcl`, `sajobs` and `tape` folders and the
  scripts) and SYSCPK, a disk with more programs
- About 3 GB on the card
- A computer with Hercules's tools for one step in the middle, with the card, or with
  the [web UI](USER_GUIDE.md#networking-and-the-web-ui) to copy two files

You type on the Pi's keyboard. The menu is on **Pause**.

## 1. The folder

Make a folder for the system in the card's `mainframe` folder, with what you
downloaded in it, and empty folders for what is made:

    mainframe/mvsgen/conf/        the four files below
    mainframe/mvsgen/jcl/         the jobs
    mainframe/mvsgen/sajobs/      instart1.sajob and the other three
    mainframe/mvsgen/tape/        vs2start.het and the others
    mainframe/mvsgen/dasd/        empty
    mainframe/mvsgen/prt/         empty
    mainframe/mvsgen/pch/         empty

Don't use the `.cnf` files that came with it: Hercules adds disks while it runs, with
scripts, which BMMainframe doesn't have. Here all disks are in the file from the
start, and the ones that aren't there yet are off until they are made.

`conf/1-restore.cnf`:

    MAINSIZE  8
    0009    1052-C
    000C    1442    sajobs/instart1.sajob
    000D    1442    sajobs/rsstart1.sajob
    000E    1442    sajobs/inspool0.sajob
    000F    1442    sajobs/rsspool0.sajob
    0150    3330    dasd/start1.3330
    0151    3330    dasd/spool0.3330
    0280    3420    tape/vs2start.het
    0281    3420    tape/vs2spool.het

`conf/2-smp.cnf`:

    MAINSIZE  8
    001F    3215-C
    0012    3505    *    eof
    0013    3525    pch/smp.txt
    000E    1403    prt/smp.txt
    0170    3420    *
    0150    3330    dasd/start1.3330
    0151    3330    dasd/spool0.3330
    0148    3350    dasd/smp000.3350
    0149    3350    dasd/work00.3350
    014A    3350    dasd/work01.3350

`conf/3-sysgen.cnf` (two of the disks have moved to other addresses):

    MAINSIZE  8
    001F    3215-C
    0012    3505    *    eof
    0013    3525    pch/sysgen.txt
    000E    1403    prt/sysgen.txt
    0170    3420    *
    0150    3330    dasd/start1.3330
    0151    3330    dasd/spool0.3330
    0148    3350    dasd/smp000.3350
    0248    3350    dasd/work00.3350
    0249    3350    dasd/work01.3350
    0149    3350    dasd/mvsres.3350
    014A    3350    dasd/mvs000.3350
    014B    3350    dasd/spool1.3350
    014C    3350    dasd/page00.3350

`conf/4-mvs.cnf`, the finished system:

    CPUSERIAL 134001
    MAINSIZE  8
    0010    3270    console
    000C    3505    *    eof
    001C    3505    *    eof
    000D    3525    pch/pch00d.txt
    001D    3525    pch/pch01d.txt
    000E    1403    prt/prt00e.txt
    000F    3211    prt/prt00f.txt
    0015    1403    prt/mvslog.txt
    0100.4  3420    *
    0310.4  3420    *
    0150    3350    dasd/mvsres.3350
    0151    3350    dasd/mvs000.3350
    0152    3350    dasd/page00.3350
    0153    3350    dasd/spool1.3350
    0250    3350    dasd/smp000.3350
    0251    3350    dasd/work00.3350
    0252    3350    dasd/work01.3350
    0253    3350    dasd/syscpk.3350
    0400.7  3270    tso

## 2. How things are done here

| In the instructions                 | On BMMainframe                                        |
|-------------------------------------|-------------------------------------------------------|
| Start Hercules with a `.cnf`        | *Mainframe*, *System*, and choose the file            |
| `ipl 150`                           | *Mainframe*, *IPL from*, 150, and *IPL*               |
| `dasdinit`, `create.dasd.sh`, `attach` | *Mainframe*, *Devices*, and Enter on the disk: it asks for the volume serial |
| `/` before what is typed            | Without it                                            |
| `devinit 12 jcl/x.jcl`              | *Put a Job in the Card Reader*                        |
| `devinit 170 tape/x.het`            | *Tape Drives*, *Mount a Tape*                         |

Switch *IPL at Power On* off in *Mainframe* until the system is finished: there is
nothing to start yet, and choosing another file would start it at once.

The typewriter shows the last 22 lines; what you type goes in the two lines at the
bottom. **Enter** sends it.

The number in a reply, `r 0,...`, is the one after the `*` in the question. When MVS
asks these during a job, answer:

| MVS asks                                        | Do                                         |
|-------------------------------------------------|--------------------------------------------|
| `IEF238D ... REPLY DEVICE NAME OR 'CANCEL'`     | Mount the job's tape, then `r 0,170`       |
| `IEF233A M 170,xxxxxx` or `IEC501A M 170,xxxxxx` | Mount the tape with that volume serial, if it isn't on the drive |
| `IEC507D REPLY 'U'-USE OR 'M'-UNLOAD`, `IEH841D`, `ICK003D` | `r 0,u`                        |
| `IEF166D`                                       | `r 0,y`                                    |

A job is finished with `$HASP395 name ENDED`. Some jobs submit others with the same
name; the tables say how many end. What they print is added to the file in `prt`,
where `condcode.rexx` of the installation resources finds the completion codes.

**Shut the system down after each part** with *Mainframe*, *Shut Down the System
(MVS)*, and copy the `dasd` folder if you have the space: it saves starting again.

## 3. Restoring the starter system

Choose `1-restore.cnf`. In *Devices* make the two disks:

| Disk | Volume serial |
|------|---------------|
| 150  | `111111`      |
| 151  | `222222`      |

Then four small programs run, two from each tape. For each: IPL from the tape, wait a
few seconds, press **Enter** on the typewriter, and when the program asks for its input
device (`DEFINE INPUT DEVICE`), type the answer:

| IPL from | Program      | Answer            | It                       |
|----------|--------------|-------------------|--------------------------|
| 280      | DASDI        | `input=1442,00c`  | initializes disk 150     |
| 280      | DUMP/RESTORE | `input=1442,00d`  | restores START1 to it    |
| 281      | DASDI        | `input=1442,00e`  | initializes disk 151     |
| 281      | DUMP/RESTORE | `input=1442,00f`  | restores SPOOL0 to it    |

Each ends with `IBC163A END OF JOB`. DASDI then waits for more cards (`IBC154A READY
READER`), which is right: go on with the next one.

The order matters. An IPL doesn't rewind the tape, so the second one from it loads the
second program. If one goes wrong, mount the tape again to begin with the first.

## 4. The distribution libraries

Choose `2-smp.cnf` and IPL from 150. This is MVS 3.7, IBM's starter system:

| It says                                | Answer                                         |
|----------------------------------------|------------------------------------------------|
| `IEA101A SPECIFY SYSTEM PARAMETERS`    | `r 0,clpa`                                     |
| `$HASP426 SPECIFY OPTIONS`             | `r 0,format,noreq` the first time, `r 0,noreq` later |
| `$HASP436 REPLY Y OR N`                | `r 1,y` (only after `format`)                  |

At `$HASP099 ALL AVAILABLE FUNCTIONS COMPLETE` it is up. Now make three disks in
*Devices*, while it runs:

| Disk | Volume serial |
|------|---------------|
| 148  | `333333`      |
| 149  | `111111`      |
| 14A  | `222222`      |

Run `smp4p44.jcl`, with the tapes `zdlib1.het` (MVS38J) and then `smp4b.het` (T74172).
Shut the system down and IPL it again, as the job says. Then, one after the other:

| Job            | Tape                   | Jobs that end | Completion codes            |
|----------------|------------------------|---------------|-----------------------------|
| `smpmount.jcl` |                        | 1             |                             |
| `smpjob00.jcl` |                        | 1             | 8, 0, 8                     |
| `smpjob01.jcl` | `zdlib1.het` (MVS38J)  | 1             | 0                           |
| `smpjob02.jcl` | `ptfs.het` (PTFS20)    | 1             | 0                           |
| `smpjob03.jcl` |                        | 1             | 0, 0, 0, 4, 0               |
| `smpjob04.jcl` | `j90012.het` (J90012)  | 1             | 0                           |
| `smpjob05.jcl` |                        | 1             | 4                           |
| `smpjob06.jcl` |                        | 1             | 4                           |
| `smpjob07.jcl` |                        | 2             | all 0                       |

`smpjob03` is the longest of all, about a third of the whole installation.

## 5. The system generation

Shut down, choose `3-sysgen.cnf`, and IPL from 150 as before, with `r 0,noreq`. When
it is up make four disks:

| Disk | Volume serial |
|------|---------------|
| 149  | `111111`      |
| 14A  | `222222`      |
| 14B  | `333333`      |
| 14C  | `444444`      |

Stage 1:

| Job            | Tape                          | Jobs that end | Completion codes |
|----------------|-------------------------------|---------------|------------------|
| `sysgen00.jcl` |                               | 3             | 0, but 8 for the first step the first time |
| `sysgen01.jcl` | `stage1.het` (STAGE1), with *Write Ring* on | 2 | 0, but 8 for CLEANUP the first time |

The tape now has the jobs of stage 2, which need some changes that a script makes. Shut
the system down, and on a computer, in a copy of the folder (from the card, or with the
web UI, `stage1.het` and back `stage2.jcl`):

```
hetget -a tape/stage1.het stage1.output 1
```

```
./stage2.rexx
```

It writes `jcl/stage2.jcl`. There is a `stage2.awk` too, for computers without REXX.
Put `stage2.jcl` in the card's `jcl` folder.

Stage 2: IPL again and run `stage2.jcl`. Its six jobs wait, held, until they are
released. Release each when the one before has ended:

    $a'sysgen1'

and so on to `sysgen6`. Codes of 4 are normal in `sysgen1` (six) and `sysgen2` (three), and
one 8 in `sysgen6`; all others are 0. Then:

| Job            | Tape                      | Jobs that end | Completion codes            |
|----------------|---------------------------|---------------|-----------------------------|
| `sysgen02.jcl` |                           | 1             | all 0                       |
| `sysgen03.jcl` | `apvtmacs.het` (PVTMAC)   | 1             | 0                           |
| `sysgen04.jcl` |                           | 2             | all 0                       |
| `sysgen05.jcl` |                           | 1             | all 0                       |
| `sysgen06.jcl` |                           | 1             | 4                           |
| `usermods.jcl` | `usermods.het` (SMPPTF)   | 7             | 0, four of them 4           |
| `fdz1d02.jcl`  | `dz1d02.het` (MVS38J)     | 2             | all 0                       |

Shut down.

## 6. The first start of the new system

Put `syscpk.3350` in `dasd` (0.1.0 needs it uncompressed: see
[MAINFRAMES.txt](MAINFRAMES.txt)): MVS doesn't go on without it. Choose `4-mvs.cnf` and IPL from 150. The console is now a
3270.

| It says                                | Answer                                         |
|----------------------------------------|------------------------------------------------|
| `IEA101A SPECIFY SYSTEM PARAMETERS`    | `r 0,clpa`                                     |
| `IFB010D ENTER 'IPL REASON,SUBSYSTEM ID' OR 'U'` | `r 0,u`                              |
| `$HASP426 SPECIFY OPTIONS`             | `r 1,format,noreq` the first time, `r 1,noreq` later |
| `$HASP479 UNABLE TO OBTAIN CKPT DATA SET LOCK` | `r 2,y` (only the first time)          |
| `$HASP436 REPLY Y OR N`                | `r 3,y` (only the first time)                  |

At `$HASP099` MVS 3.8j is up. Put a job in the reader to see it work. In *Mainframe*
switch *IPL at Power On* on again.

What is left in Jay Moseley's instructions are user volumes, catalogs and TSO users
(`mvs00.jcl` and the ones after it). They are ordinary jobs on the running system, and
weren't part of the test above. The disks for them, a 3380 and a 3390, are made in
*Devices* too: add them to `4-mvs.cnf`.

## If something goes wrong

- **A disk stays off**: *Devices* says why. If a system was running when you made it,
  type `v 149,online`, with its address.
- **Nothing happens after an IPL from a tape**: press Enter on the typewriter once. It is
  the Request key.
- **A job waits**: look for a line with `*` on the typewriter that has no answer yet. `d r,l`
  shows them.
- **`IEC509A F 170`**: the tape needs the write ring. Mount it again with *Write Ring* on.
- **`ABEND S2F3`**: the system was switched off while this job ran. Submit it again.
- **`ABEND S806` for a program that is there**, such as IEHPROGM: this was seen once in
  the tests, in the first step of `sysgen04`. It didn't happen again in six more runs
  of that job, or in thousands of steps made to provoke it, and the cause isn't known.
  The disks were in order: go back to the last copy if you have one, or submit the job
  again.
- **Another completion code**: stop there, go back to the last copy of the disks and look
  at what the step printed. Later jobs build on it.
