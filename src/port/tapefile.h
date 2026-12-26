/*
 * tapefile.h - magnetic tapes as files (tapefile.c): Hercules's .aws and
 * .het.
 *
 * This file is part of BMMainframe, a bare metal IBM System/370 emulator for
 * the Raspberry Pi. See LICENSE for licensing details.
 */

#ifndef BMMAINFRAME_TAPEFILE_H_
#define BMMAINFRAME_TAPEFILE_H_

#include <stdint.h>
#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The longest block: what one channel command can transfer. */
#define TAPE_BLOCK 65535

enum tape_result {
	TAPE_OK,
	TAPE_MARK,             /* a tape mark, which it moved over */
	TAPE_START,            /* at the load point: nothing is before it */
	TAPE_END,              /* nothing was ever written further on */
	TAPE_BAD,              /* can't be read: damaged, or not a tape */
	TAPE_CARD              /* the card is full, or broken */
};

struct tape {
	FILE *file;
	long at;               /* where the next block's header is */
	long file_at;          /* where the file is, or -1 */
	unsigned before;       /* the length of the chunk before it, without its header */
	int compress;          /* writes compressed blocks: a .het */
	int writing;           /* the last thing done to the file */
	int cut;               /* what was after the last block written is gone */
	uint8_t *packed;       /* a compressed block */
};

/* Opens the tape in the file PATH at its load point. Returns NULL, or why
   it can't. READ_ONLY is set if the file can't be written to. */
const char *tape_open(struct tape *t, const char *path, int *read_only);
/* Returns -1 if something couldn't be written. */
int tape_close(struct tape *t);

void tape_rewind(struct tape *t);
int tape_at_start(const struct tape *t);
/* The next block, or the one before, into DATA (TAPE_BLOCK bytes; NULL to
   only move over it). */
enum tape_result tape_read(struct tape *t, uint8_t *data, unsigned *n);
enum tape_result tape_read_back(struct tape *t, uint8_t *data, unsigned *n);
/* Writing a block, or a tape mark (N = 0), ends the tape there. */
enum tape_result tape_write(struct tape *t, const uint8_t *data, unsigned n);

/* Makes a new tape, as IBM's IEHINITT labels one, with the volume serial
   number VOLSER (1-6 letters, digits, $, # and @, in ASCII). Returns NULL, or
   why it can't. An existing file is left alone. */
const char *tape_make(const char *path, const char *volser);
/* The volume serial number of the tape in PATH in VOLSER, or "" if it has
   none. */
void tape_volser(const char *path, char volser[7]);

#ifdef __cplusplus
}
#endif

#endif /* BMMAINFRAME_TAPEFILE_H_ */
