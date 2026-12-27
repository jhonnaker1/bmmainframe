/*
 * cckd.h - Hercules's compressed disk images (cckd.c).
 *
 * This file is part of BMMainframe, a bare metal IBM System/370 emulator for
 * the Raspberry Pi. See LICENSE for licensing details.
 */

#ifndef BMMAINFRAME_CCKD_H_
#define BMMAINFRAME_CCKD_H_

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

struct cckd;

#define CCKD_HEADERS 1024

/* Looks at a disk's first CCKD_HEADERS bytes. Returns 0 for one that isn't
   compressed, 1 for one that is, with its CYLINDERS, and -1 for one that
   can't be used, and WHY. */
int cckd_look(const uint8_t *head, unsigned *cylinders, const char **why);

/* The disk in F, which stays the caller's and is SIZE bytes. NULL: see WHY. */
struct cckd *cckd_open(FILE *f, uint64_t size, int writable, const char **why);
void cckd_close(struct cckd *c);

/* As if it were not compressed: a header of 512 bytes, and the tracks. A write
   is of whole tracks. They return how much was read or written. */
size_t cckd_read(struct cckd *c, uint64_t at, void *to, size_t n);
size_t cckd_write(struct cckd *c, uint64_t at, const void *from, size_t n);
uint64_t cckd_size(const struct cckd *c);
/* How much of a TRACK is kept: what is after its last record's end mark, left
   from longer ones, is read as zeros. */
unsigned cckd_track_length(const struct cckd *c, const uint8_t *track);

/* Makes what was written since the last time part of the disk. Until then the
   disk on the card is as it was. Returns -1 if it can't be written. */
int cckd_save(struct cckd *c);

#endif /* BMMAINFRAME_CCKD_H_ */
