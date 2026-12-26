/*
 * diskcache.h - the disks' tracks, kept in memory (diskcache.c).
 *
 * This file is part of BMMainframe, a bare metal IBM System/370 emulator for
 * the Raspberry Pi. See LICENSE for licensing details.
 */

#ifndef BMMAINFRAME_DISKCACHE_H_
#define BMMAINFRAME_DISKCACHE_H_

#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Only reads of these sizes are kept: a track is from 16 to 56 KB. */
#define DISKCACHE_SMALLEST 2048
#define DISKCACHE_SLOT 57344

/* The memory to use, which stays its own. Without, nothing is kept. */
void diskcache_init(void *memory, size_t size);
/* Copies SIZE bytes from POSITION in F, if they are there. Returns TRUE then. */
int diskcache_read(FILE *f, long position, void *to, size_t size);
/* They were just read from the card. */
void diskcache_add(FILE *f, long position, const void *from, size_t size);
/* They were just written, one or more tracks of those before. */
void diskcache_write(FILE *f, long position, const void *from, size_t size);
/* F is closed, or what is in it isn't known. */
void diskcache_forget(FILE *f);
/* Tracks asked for since the start, those that were there, and kept now (MB). */
void diskcache_stats(unsigned long *asked, unsigned long *found, unsigned *mb);

#ifdef __cplusplus
}
#endif

#endif /* BMMAINFRAME_DISKCACHE_H_ */
