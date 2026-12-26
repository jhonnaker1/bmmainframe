/*
 * diskcache.c - the disks' tracks, kept in memory.
 *
 * MVS goes back and forth between a few places of its disks: starting TK5
 * reads 34 MB of different tracks, but goes to another cylinder 2,500 times.
 * Tracks that were read or written stay here, the ones used last. What is
 * written goes to the card as before; nothing is only here.
 *
 * This file is part of BMMainframe, a bare metal IBM System/370 emulator for
 * the Raspberry Pi. See LICENSE for licensing details.
 */

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "diskcache.h"

struct slot {
	FILE *file;            /* NULL: free */
	long position;
	uint32_t size;
	int32_t next;          /* with the same hash, or free */
	int32_t newer, older;
};

static uint8_t *memory;
static struct slot *slots;
static int32_t *table;
static uint32_t slot_n, used, table_mask;
static int32_t newest, oldest, unused;
static unsigned long asked, found;

/* A track's size in each file. */
#define FILES 160
static struct { FILE *file; uint32_t size; } files[FILES];

static uint32_t hash(const FILE *f, long position)
{
	uint64_t h = ((uint64_t) (uintptr_t) f >> 4) * 0x9E3779B97F4A7C15ull
	             ^ (uint64_t) position * 0xC2B2AE3D27D4EB4Full;
	return (uint32_t) (h >> 32) & table_mask;
}

void diskcache_init(void *m, size_t size)
{
	uint32_t n = (uint32_t) (size / DISKCACHE_SLOT), entries = 1;
	free(slots);
	free(table);
	memory = NULL;
	slots = NULL;
	table = NULL;
	slot_n = used = 0;
	newest = oldest = unused = -1;
	memset(files, 0, sizeof files);
	if (m == NULL || n < 2)
		return;
	while (entries < n * 2)
		entries *= 2;
	slots = calloc(n, sizeof *slots);
	table = malloc(entries * sizeof *table);
	if (slots == NULL || table == NULL) {
		free(slots);
		free(table);
		slots = NULL;
		table = NULL;
		return;
	}
	memset(table, 0xFF, entries * sizeof *table);
	table_mask = entries - 1;
	memory = m;
	slot_n = n;
}

static void unlink_age(int32_t i)
{
	struct slot *s = &slots[i];
	if (s->newer >= 0)
		slots[s->newer].older = s->older;
	else
		newest = s->older;
	if (s->older >= 0)
		slots[s->older].newer = s->newer;
	else
		oldest = s->newer;
}

static void make_newest(int32_t i)
{
	slots[i].newer = -1;
	slots[i].older = newest;
	if (newest >= 0)
		slots[newest].newer = i;
	else
		oldest = i;
	newest = i;
}

static int32_t find(const FILE *f, long position)
{
	int32_t i;
	if (memory == NULL)
		return -1;
	for (i = table[hash(f, position)]; i >= 0; i = slots[i].next)
		if (slots[i].file == f && slots[i].position == position)
			return i;
	return -1;
}

/* Takes it out; it is on no list then. */
static void take_out(int32_t i)
{
	int32_t *p = &table[hash(slots[i].file, slots[i].position)];
	while (*p != i)
		p = &slots[*p].next;
	*p = slots[i].next;
	unlink_age(i);
	slots[i].file = NULL;
}

int diskcache_read(FILE *f, long position, void *to, size_t size)
{
	int32_t i;
	if (size < DISKCACHE_SMALLEST || size > DISKCACHE_SLOT)
		return 0;
	asked++;
	i = find(f, position);
	if (i < 0 || slots[i].size != size)
		return 0;
	memcpy(to, memory + (size_t) i * DISKCACHE_SLOT, size);
	if (i != newest) {
		unlink_age(i);
		make_newest(i);
	}
	found++;
	return 1;
}

void diskcache_add(FILE *f, long position, const void *from, size_t size)
{
	int32_t i, *head;
	int n, empty = -1;
	if (memory == NULL || size < DISKCACHE_SMALLEST || size > DISKCACHE_SLOT)
		return;
	for (n = 0; n < FILES && files[n].file != f; n++)
		if (files[n].file == NULL && empty < 0)
			empty = n;
	if (n == FILES) {
		if (empty < 0)
			return;
		files[empty].file = f;
		files[empty].size = (uint32_t) size;
	} else if (files[n].size != size) {
		return;                /* not a whole track */
	}
	i = find(f, position);
	if (i >= 0) {
		unlink_age(i);
	} else {
		if (unused >= 0) {
			i = unused;
			unused = slots[i].next;
		} else if (used < slot_n) {
			i = (int32_t) used++;
		} else {
			i = oldest;
			take_out(i);
		}
		head = &table[hash(f, position)];
		slots[i].file = f;
		slots[i].position = position;
		slots[i].size = (uint32_t) size;
		slots[i].next = *head;
		*head = i;
	}
	memcpy(memory + (size_t) i * DISKCACHE_SLOT, from, size);
	make_newest(i);
}

void diskcache_write(FILE *f, long position, const void *from, size_t size)
{
	size_t track, at;
	int n;
	if (memory == NULL)
		return;
	for (n = 0; n < FILES && files[n].file != f; n++)
		;
	if (n == FILES)
		return;                /* a printer's, or a disk nothing was read from */
	track = files[n].size;
	if (size % track != 0) {
		diskcache_forget(f);
		return;
	}
	for (at = 0; at < size; at += track)
		diskcache_add(f, position + (long) at, (const uint8_t *) from + at, track);
}

void diskcache_forget(FILE *f)
{
	int32_t i, older;
	int n;
	for (n = 0; n < FILES && files[n].file != f; n++)
		;
	if (n == FILES || f == NULL)
		return;
	files[n].file = NULL;
	for (i = newest; i >= 0; i = older) {
		older = slots[i].older;
		if (slots[i].file == f) {
			take_out(i);
			slots[i].next = unused;
			unused = i;
		}
	}
}

void diskcache_stats(unsigned long *a, unsigned long *h, unsigned *mb)
{
	int32_t i;
	unsigned kept = 0;
	for (i = newest; memory != NULL && i >= 0; i = slots[i].older)
		kept++;
	*a = asked;
	*h = found;
	*mb = (unsigned) ((unsigned long long) kept * DISKCACHE_SLOT >> 20);
}
