/*
 * mainframe.h - the emulated System/370 (mainframe.c): its configuration,
 * devices and operator's panel.
 *
 * This file is part of BMMainframe, a bare metal IBM System/370 emulator for
 * the Raspberry Pi. See LICENSE for licensing details.
 */

#ifndef BMMAINFRAME_MAINFRAME_H_
#define BMMAINFRAME_MAINFRAME_H_

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>

#define MF_DEVICES 128
#define MF_PATH    256

enum mf_kind { MF_DISK, MF_PRINTER, MF_READER, MF_PUNCH, MF_TERMINAL, MF_CONSOLE, MF_TAPE, MF_OTHER };

/* A device of the configuration file. */
struct mf_device {
	unsigned address;      /* 0x150 */
	char type[8];          /* "3350" */
	enum mf_kind kind;
	char path[MF_PATH];    /* its file, or "" */
	int ring;              /* a tape drive: tapes put on it can be written to */
	int eof;               /* a reader: empty is the end of its cards, not a fault */
	int online;            /* it is there for the mainframe */
	int missing;           /* a disk: its file isn't there */
	int port;              /* a reader: the network port its cards come from, or 0 */
	int port_local;        /* only from the computer it runs on */
	int ebcdic;            /* cards from there are in EBCDIC */
	int line;              /* a terminal's line (simh.h), or which typewriter it is */
	const char *problem;   /* why it isn't online, or NULL */
};

/* Reads a configuration file, in Hercules's form, and switches the
   mainframe on with its devices. Returns 0, or -1 with why in ERROR.
   Again: what was there is switched off first. */
int mf_power_on(const char *config, char *error, unsigned size);
/* Writes everything to the disk images and lets go of the files. */
void mf_power_off(void);
int mf_is_on(void);

int mf_device_count(void);
const struct mf_device *mf_device(int n);
unsigned mf_memory_mb(void);

/* Loads the operating system from the disk (or tape, or cards) at ADDRESS (0: the
   configuration's IPL statement, or else its first disk). Returns 0 or -1. */
int mf_ipl(unsigned address);
unsigned mf_ipl_address(void);

enum mf_state {
	MF_OFF,        /* switched off, or not IPLed yet */
	MF_RUNNING,
	MF_STOPPED,    /* a disabled wait state */
	MF_FAILED
};
/* Runs it until UNTIL (host_time()). */
enum mf_state mf_run(double until);
enum mf_state mf_state(void);
/* The program status word, as the panel's lights: 2 words. */
void mf_psw(unsigned psw[2]);
/* The operator's interrupt key. */
void mf_interrupt(void);

/* Writes what the mainframe wrote to the files. Returns -1 if some of it
   couldn't be written. */
int mf_save(void);
/* Counts up with every disk transfer. */
unsigned mf_disk_activity(void);

/* Makes the blank disk that device N, a disk whose file is missing, needs: a
   model of its type (newdisk.h). It is online then, also while the system
   runs. Returns NULL, or why it can't. */
struct disk_model;
int mf_disk_fits(int n, const struct disk_model *m);
const char *mf_make_disk(int n, const struct disk_model *m, const char *volser,
                         int (*progress)(int percent));

/* Puts a deck of cards (a text file, usually JCL) in the first card reader.
   Decks wait for the one before. Returns 0, or -1 if there are too many or
   no reader. */
int mf_submit(const char *path);
/* A deck that isn't in a file, for device N, a reader, which takes it over: text,
   or 80 bytes of EBCDIC to a card. Returns 0, or -1, and it is still the caller's. */
struct card_chunk {
	struct card_chunk *next;
	unsigned n;
	uint8_t data[16384 - 64];      /* fits the heap's 16 KB blocks */
};
enum { CARDS_FOUND_OUT, CARDS_TEXT, CARDS_EBCDIC };
int mf_submit_cards(int n, struct card_chunk *first, int ebcdic);
void mf_free_cards(struct card_chunk *first);
int mf_decks_waiting(void);

/* Tapes: puts the one in the file PATH on device N, a tape drive, or takes
   its tape off. With the drive's RING tapes can be written on, from the next
   one that is put on. mf_mount() returns NULL, or why it can't. */
const char *mf_mount(int n, const char *path);
void mf_unmount(int n);
void mf_set_ring(int n, int ring);
/* Whether the tape on it can be written on: with the ring, if its file can. */
int mf_tape_writable(int n);
/* The first drive without a tape, or -1. */
int mf_empty_drive(void);
/* The system takes tapes off itself when it is done with them: a drive
   it did that to since the last call, with the tape's file in PATH, or -1. */
int mf_unloaded(char path[MF_PATH]);

/* Jobs can give Hercules's console commands (its DIAGNOSE 8). These are done:
     devinit 480 NAME.aws [ro]     puts a tape on a drive
     devinit 480 *                 takes it off
     devinit 00C NAME.jcl [ebcdic] puts a deck in a card reader
     devinit 00E NAME.txt          a printer or punch goes on in that file
     devlist [480 | TAPE | 3420]   lists the devices, in the log if the program
                                   doesn't ask for the answer
   for files in the system's folder, or for tapes and decks these. What came of a
   command since the last call, for the user, or NULL. */
void mf_set_card_folders(const char *tapes, const char *jobs);
const char *mf_command_done(void);

#ifdef __cplusplus
}
#endif

#endif /* BMMAINFRAME_MAINFRAME_H_ */
