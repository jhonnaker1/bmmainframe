/*
 * tape.h - the IBM 3420 tape drives (tape.c), for mainframe.c.
 *
 * This file is part of BMMainframe, a bare metal IBM System/370 emulator for
 * the Raspberry Pi. See LICENSE for licensing details.
 */

#ifndef BMMAINFRAME_TAPE_H_
#define BMMAINFRAME_TAPE_H_

/* After the simulator's headers. */

#define TAPE_DRIVES 16

/* Puts the tape in the file PATH on the drive, with a WRITE ring or not, and
   tells the operating system that the drive is ready. Returns NULL, or why it
   can't. */
const char *tape_mount(UNIT *u, const char *path, int write);
/* Takes it off, as an operator would. */
void tape_unmount(UNIT *u);
/* Whether there is a tape, which the system's "rewind and unload" takes off
   too, and whether it can be written on. */
int tape_mounted(const UNIT *u);
int tape_writable(const UNIT *u);
/* Counts up with every tape command. */
unsigned tape_activity(void);

#endif /* BMMAINFRAME_TAPE_H_ */
